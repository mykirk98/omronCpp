#include "FakeLiveCamera.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <expected>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFormat.h"
#include "CameraFrame.h"
#include "CameraSettings.h"
#include "ILiveCamera.h"

// Keys of a signal that the program gives a camera. Only that they are not those from before matters to a test.
static constexpr int64_t SIGNAL_DEVICE_KEY = 11;
static constexpr int64_t SIGNAL_GROUP_KEY = 12;
static constexpr int64_t SIGNAL_GROUP_MASK = 13;

static constexpr double NS_PER_MS = 1'000'000.0;

/** @brief Name a setting as `GetCalls` does. */
static std::string_view GetSettingName(CameraSetting setting) noexcept
{
    switch (setting)
    {
    case CameraSetting::Exposure:
        return "Exposure";
    case CameraSetting::Gain:
        return "Gain";
    case CameraSetting::FrameRate:
        return "FrameRate";
    case CameraSetting::BalanceRed:
        return "BalanceRed";
    case CameraSetting::BalanceBlue:
        return "BalanceBlue";
    }

    return "Unknown";
}

/** @brief Name a mode as `GetCalls` does. */
static std::string_view GetModeName(ShootingMode mode) noexcept
{
    switch (mode)
    {
    case ShootingMode::Continuous:
        return "Continuous";
    case ShootingMode::OnRequest:
        return "OnRequest";
    case ShootingMode::OnSignal:
        return "OnSignal";
    }

    return "Unknown";
}

/** @brief Get how a camera is set to capture after it changed to a mode. */
static ShootingSetup ChangeMode(const ShootingSetup& before, ShootingMode mode)
{
    // A camera keeps what the new mode does not need.
    ShootingSetup setup = before;
    setup.sMode = mode == ShootingMode::Continuous ? "Off" : "On";
    if (mode == ShootingMode::OnRequest)
    {
        setup.sSignalSource = "Software";
    }
    else if (mode == ShootingMode::OnSignal)
    {
        setup.sSignalSource = "Action0";
        setup.signalGroupKey = SIGNAL_GROUP_KEY;
        setup.signalGroupMask = SIGNAL_GROUP_MASK;
    }

    return setup;
}

/** @brief Make the error of something that did not work. */
static std::unexpected<CameraError> MakeFailed(std::string sCause)
{
    return std::unexpected{CameraError{.kind = CameraErrorKind::Failed, .sCause = std::move(sCause)}};
}

/** @brief Make the error of something that took too long. */
static std::unexpected<CameraError> MakeTimedOut(std::string sCause)
{
    return std::unexpected{CameraError{.kind = CameraErrorKind::TimedOut, .sCause = std::move(sCause)}};
}

/** @brief Look up what a test set for a key, or that it works when nothing was set. */
template <typename Results, typename Key>
static std::expected<void, CameraError> FindResult(const Results& results, Key key)
{
    const auto found = results.find(key);
    return found == results.end() ? std::expected<void, CameraError>{} : found->second;
}

/**
 * @brief The connection to a camera in memory. The camera does what the functions say.
 */
class CFakeLiveCamera::CConnection final : public ILiveCamera
{
public:
    /**
     * @param camera Camera that is connected; must outlive this object.
     * @param format Format that the camera has now.
     */
    CConnection(CFakeLiveCamera& camera, CameraFormat format)
        : m_camera{camera},
          m_format{std::move(format)}
    {
    }

    ~CConnection() override;

    CConnection(const CConnection&) = delete;
    CConnection& operator=(const CConnection&) = delete;
    CConnection(CConnection&&) = delete;
    CConnection& operator=(CConnection&&) = delete;

    [[nodiscard]] const CameraFormat& GetFormat() const noexcept override;
    [[nodiscard]] std::expected<SettingValue, CameraError> Read(CameraSetting setting) override;
    [[nodiscard]] std::expected<void, CameraError> Write(CameraSetting setting, double value) override;
    [[nodiscard]] std::expected<void, CameraError> StartWhiteBalance() override;
    [[nodiscard]] std::expected<bool, CameraError> IsWhiteBalanceRunning() override;
    [[nodiscard]] std::expected<void, CameraError> StopWhiteBalance() override;
    [[nodiscard]] std::expected<ShootingSetup, CameraError> ReadShooting() override;
    [[nodiscard]] std::expected<void, CameraError> RestoreShooting(const ShootingSetup& setup, bool bSignalKeys) override;
    [[nodiscard]] std::expected<bool, CameraError> ReadClockSync() override;
    [[nodiscard]] std::expected<void, CameraError> WriteClockSync(bool bOn) override;
    [[nodiscard]] std::expected<std::optional<std::string>, CameraError> ReadClock() override;
    [[nodiscard]] std::expected<void, CameraError> Shoot(ShootingMode mode, FrameHandler onFrame) override;
    [[nodiscard]] std::expected<void, CameraError> RequestImage() override;
    [[nodiscard]] std::expected<CameraFrame, CameraError> WaitForImage(std::chrono::milliseconds timeout) override;
    [[nodiscard]] std::expected<uint64_t, CameraError> ReadLostFrameCount() override;

private:
    /** @brief Tell whether the camera does something now. The caller holds the lock of the camera. */
    [[nodiscard]] std::expected<void, CameraError> Check(CameraTask task) const;

    /** @brief Tell whether the camera has a setting and answers. The caller holds the lock of the camera. */
    [[nodiscard]] std::expected<void, CameraError> CheckSetting(CameraSetting setting) const;

    /** @brief Draw an image in the color of the camera. */
    [[nodiscard]] cv::Mat Draw(const cv::Size& size) const;

    CFakeLiveCamera& m_camera;
    const CameraFormat m_format;
};

CFakeLiveCamera::CConnection::~CConnection()
{
    m_camera.Record("Disconnect");
    {
        const std::scoped_lock lock{m_camera.m_deliveryMutex};
        m_camera.m_onFrame = {};
    }

    std::function<void()> onDisconnect;
    {
        const std::scoped_lock lock{m_camera.m_mutex};
        onDisconnect = m_camera.m_onDisconnect;
    }
    if (onDisconnect)
    {
        onDisconnect();
    }

    const std::scoped_lock lock{m_camera.m_mutex};
    m_camera.m_bConnected = false;
}

const CameraFormat& CFakeLiveCamera::CConnection::GetFormat() const noexcept
{
    return m_format;
}

std::expected<SettingValue, CameraError> CFakeLiveCamera::CConnection::Read(CameraSetting setting)
{
    m_camera.Record(std::format("Read {}", GetSettingName(setting)));

    const std::scoped_lock lock{m_camera.m_mutex};
    return CheckSetting(setting)
        .and_then([this, setting] { return FindResult(m_camera.m_readResults, setting); })
        .transform([this, setting] { return m_camera.m_values.at(setting); });
}

std::expected<void, CameraError> CFakeLiveCamera::CConnection::Write(CameraSetting setting, double value)
{
    m_camera.Record(std::format("Write {} {}", GetSettingName(setting), value));

    std::function<void(CameraSetting setting, double value)> onWrite;
    {
        const std::scoped_lock lock{m_camera.m_mutex};
        onWrite = m_camera.m_onWrite;
    }
    if (onWrite)
    {
        onWrite(setting, value);
    }

    const std::scoped_lock lock{m_camera.m_mutex};
    const std::expected<void, CameraError> result = CheckSetting(setting).and_then([this, setting] { return FindResult(m_camera.m_writeResults, setting); });
    if (!result)
    {
        return result;
    }

    SettingValue& current = m_camera.m_values.at(setting);
    if (value < current.minimum || value > current.maximum)
    {
        return MakeFailed("value out of range");
    }

    current.value = value;
    if (const auto found = m_camera.m_followers.find(setting); found != m_camera.m_followers.end())
    {
        m_camera.m_values[found->second.setting] = found->second.getValue(value);
    }

    return {};
}

std::expected<void, CameraError> CFakeLiveCamera::CConnection::StartWhiteBalance()
{
    m_camera.Record("StartWhiteBalance");

    const std::scoped_lock lock{m_camera.m_mutex};
    const std::expected<void, CameraError> result = Check(CameraTask::StartWhiteBalance).and_then([this] { return CheckSetting(CameraSetting::BalanceRed); });
    if (result)
    {
        m_camera.m_bBalancing = true;
    }

    return result;
}

std::expected<bool, CameraError> CFakeLiveCamera::CConnection::IsWhiteBalanceRunning()
{
    m_camera.Record("IsWhiteBalanceRunning");

    const std::scoped_lock lock{m_camera.m_mutex};
    if (const std::expected<void, CameraError> result = Check(CameraTask::IsWhiteBalanceRunning); !result)
    {
        return std::unexpected{result.error()};
    }

    if (m_camera.m_bBalancing && m_camera.m_bBalanceEnds)
    {
        m_camera.m_values.at(CameraSetting::BalanceRed).value = m_camera.m_balancedRed;
        m_camera.m_values.at(CameraSetting::BalanceBlue).value = m_camera.m_balancedBlue;
        m_camera.m_bBalancing = false;
    }

    return m_camera.m_bBalancing;
}

std::expected<void, CameraError> CFakeLiveCamera::CConnection::StopWhiteBalance()
{
    m_camera.Record("StopWhiteBalance");

    const std::scoped_lock lock{m_camera.m_mutex};
    const std::expected<void, CameraError> result = Check(CameraTask::StopWhiteBalance);
    if (result)
    {
        m_camera.m_bBalancing = false;
    }

    return result;
}

std::expected<ShootingSetup, CameraError> CFakeLiveCamera::CConnection::ReadShooting()
{
    m_camera.Record("ReadShooting");

    const std::scoped_lock lock{m_camera.m_mutex};
    return Check(CameraTask::ReadShooting).transform([this] { return m_camera.m_shooting; });
}

std::expected<void, CameraError> CFakeLiveCamera::CConnection::RestoreShooting(const ShootingSetup& setup, bool bSignalKeys)
{
    m_camera.Record(std::format("RestoreShooting {} {}{}", setup.sMode, setup.sSignalSource, bSignalKeys ? " with keys" : ""));

    const std::scoped_lock lock{m_camera.m_mutex};
    const std::expected<void, CameraError> result = Check(CameraTask::RestoreShooting);
    if (!result)
    {
        return result;
    }

    const ShootingSetup before = std::exchange(m_camera.m_shooting, setup);
    if (bSignalKeys)
    {
        m_camera.m_signalDeviceKey = 0;
    }
    else
    {
        m_camera.m_shooting.signalGroupKey = before.signalGroupKey;
        m_camera.m_shooting.signalGroupMask = before.signalGroupMask;
    }

    return {};
}

std::expected<bool, CameraError> CFakeLiveCamera::CConnection::ReadClockSync()
{
    m_camera.Record("ReadClockSync");

    const std::scoped_lock lock{m_camera.m_mutex};
    return Check(CameraTask::ReadClockSync).transform([this] { return m_camera.m_bClockSync; });
}

std::expected<void, CameraError> CFakeLiveCamera::CConnection::WriteClockSync(bool bOn)
{
    m_camera.Record(std::format("WriteClockSync {}", bOn));

    const std::scoped_lock lock{m_camera.m_mutex};
    return Check(CameraTask::WriteClockSync).transform([this, bOn] { m_camera.m_bClockSync = bOn; });
}

std::expected<std::optional<std::string>, CameraError> CFakeLiveCamera::CConnection::ReadClock()
{
    m_camera.Record("ReadClock");

    const std::scoped_lock lock{m_camera.m_mutex};
    return Check(CameraTask::ReadClock).transform([this] { return m_camera.m_bClockSync ? m_camera.m_clock : std::nullopt; });
}

std::expected<void, CameraError> CFakeLiveCamera::CConnection::Shoot(ShootingMode mode, FrameHandler onFrame)
{
    m_camera.Record(std::format("Shoot {}", GetModeName(mode)));

    std::function<void(ShootingMode mode)> onShoot;
    {
        const std::scoped_lock lock{m_camera.m_mutex};
        onShoot = m_camera.m_onShoot;
    }
    if (onShoot)
    {
        onShoot(mode);
    }

    const std::scoped_lock deliveryLock{m_camera.m_deliveryMutex};
    const std::scoped_lock lock{m_camera.m_mutex};
    const std::expected<void, CameraError> result = Check(CameraTask::Shoot);
    if (!result)
    {
        return result;
    }

    m_camera.m_onFrame = mode == ShootingMode::Continuous ? std::move(onFrame) : FrameHandler{};
    m_camera.m_shooting = ChangeMode(m_camera.m_shooting, mode);
    m_camera.m_signalDeviceKey = mode == ShootingMode::OnSignal ? SIGNAL_DEVICE_KEY : m_camera.m_signalDeviceKey;
    m_camera.m_requestCount = 0;
    m_camera.m_bImageRequested = false;
    m_camera.m_signaledImage.reset();
    m_camera.m_mode = mode;
    return {};
}

std::expected<void, CameraError> CFakeLiveCamera::CConnection::RequestImage()
{
    m_camera.Record("RequestImage");

    const std::scoped_lock lock{m_camera.m_mutex};
    if (const std::expected<void, CameraError> result = Check(CameraTask::RequestImage); !result)
    {
        return result;
    }

    if (m_camera.m_mode != ShootingMode::OnRequest)
    {
        return MakeFailed("the camera does not shoot on request");
    }

    ++m_camera.m_requestCount;
    m_camera.m_bImageRequested = true;
    return {};
}

std::expected<CameraFrame, CameraError> CFakeLiveCamera::CConnection::WaitForImage(std::chrono::milliseconds timeout)
{
    m_camera.Record(std::format("WaitForImage {}", timeout));

    ImageAnswer answer;
    size_t number = 0;
    {
        const std::scoped_lock lock{m_camera.m_mutex};
        if (!m_camera.m_mode || m_camera.m_mode == ShootingMode::Continuous)
        {
            return MakeFailed("the camera does not shoot on request or on a signal");
        }

        if (const std::optional<SignaledImage> signaled = std::exchange(m_camera.m_signaledImage, std::nullopt); signaled && m_camera.m_bResponding)
        {
            return signaled->result.transform([&] { return CameraFrame{.image = Draw(signaled->size), .cameraTimeNs = signaled->cameraTimeNs, .receivedAt = signaled->receivedAt}; });
        }

        if (!m_camera.m_bResponding || !m_camera.m_bImageRequested)
        {
            return MakeTimedOut("no image came");
        }

        m_camera.m_bImageRequested = false;
        answer = m_camera.m_answer;
        number = m_camera.m_requestCount;
    }

    if (answer)
    {
        return answer(number);
    }

    return CameraFrame{.image = Draw({8, 8}), .receivedAt = std::chrono::steady_clock::now()};
}

std::expected<uint64_t, CameraError> CFakeLiveCamera::CConnection::ReadLostFrameCount()
{
    m_camera.Record("ReadLostFrameCount");

    const std::scoped_lock lock{m_camera.m_mutex};
    return Check(CameraTask::ReadLostFrameCount).transform([this] { return m_camera.m_lostCount; });
}

std::expected<void, CameraError> CFakeLiveCamera::CConnection::Check(CameraTask task) const
{
    if (!m_camera.m_bResponding)
    {
        return MakeTimedOut("the camera does not answer");
    }

    return FindResult(m_camera.m_taskResults, task);
}

std::expected<void, CameraError> CFakeLiveCamera::CConnection::CheckSetting(CameraSetting setting) const
{
    if (!m_camera.m_bResponding)
    {
        return MakeTimedOut("the camera does not answer");
    }

    const bool bBalance = setting == CameraSetting::BalanceRed || setting == CameraSetting::BalanceBlue;
    if (bBalance && m_format.kind != PixelKind::Bayer8)
    {
        return MakeFailed("the camera has no white balance");
    }

    return {};
}

cv::Mat CFakeLiveCamera::CConnection::Draw(const cv::Size& size) const
{
    return {size, m_format.kind == PixelKind::Bayer8 ? CV_8UC3 : CV_8UC1, cv::Scalar::all(128)};
}

CFakeLiveCamera::CFakeLiveCamera(CameraDescriptor camera, CameraFormat format, std::function<void(const std::string& sCall)> onCall)
    : m_camera{std::move(camera)},
      m_onCall{std::move(onCall)},
      m_format{std::move(format)},
      m_values{{CameraSetting::Exposure, {.value = 10.0, .minimum = 0.01, .maximum = 16'000.0}},
               {CameraSetting::Gain, {.value = 0.0, .minimum = 0.0, .maximum = 20.8}},
               {CameraSetting::FrameRate, {.value = 20.0, .minimum = 0.06, .maximum = 20.0}},
               {CameraSetting::BalanceRed, {.value = 24.0, .minimum = 0.0, .maximum = 255.0}},
               {CameraSetting::BalanceBlue, {.value = 94.0, .minimum = 0.0, .maximum = 255.0}}}
{
}

void CFakeLiveCamera::SetFormat(CameraFormat format)
{
    const std::scoped_lock lock{m_mutex};
    m_format = std::move(format);
}

void CFakeLiveCamera::SetInUse(bool bInUse)
{
    const std::scoped_lock lock{m_mutex};
    m_bInUse = bInUse;
}

void CFakeLiveCamera::SetResponding(bool bResponding)
{
    const std::scoped_lock lock{m_mutex};
    m_bResponding = bResponding;
}

void CFakeLiveCamera::SetOpenResult(std::expected<void, CameraError> result)
{
    const std::scoped_lock lock{m_mutex};
    m_openResult = std::move(result);
}

void CFakeLiveCamera::SetOpenTime(std::chrono::milliseconds openTime)
{
    const std::scoped_lock lock{m_mutex};
    m_openTime = openTime;
}

void CFakeLiveCamera::SetOnOpen(std::function<void(const std::stop_token& stopToken)> onOpen)
{
    const std::scoped_lock lock{m_mutex};
    m_onOpen = std::move(onOpen);
}

void CFakeLiveCamera::SetOnOpened(std::function<void()> onOpened)
{
    const std::scoped_lock lock{m_mutex};
    m_onOpened = std::move(onOpened);
}

void CFakeLiveCamera::SetOnDisconnect(std::function<void()> onDisconnect)
{
    const std::scoped_lock lock{m_mutex};
    m_onDisconnect = std::move(onDisconnect);
}

void CFakeLiveCamera::SetOnWrite(std::function<void(CameraSetting setting, double value)> onWrite)
{
    const std::scoped_lock lock{m_mutex};
    m_onWrite = std::move(onWrite);
}

void CFakeLiveCamera::SetOnShoot(std::function<void(ShootingMode mode)> onShoot)
{
    const std::scoped_lock lock{m_mutex};
    m_onShoot = std::move(onShoot);
}

void CFakeLiveCamera::SetReadResult(CameraSetting setting, std::expected<void, CameraError> result)
{
    const std::scoped_lock lock{m_mutex};
    m_readResults[setting] = std::move(result);
}

void CFakeLiveCamera::SetWriteResult(CameraSetting setting, std::expected<void, CameraError> result)
{
    const std::scoped_lock lock{m_mutex};
    m_writeResults[setting] = std::move(result);
}

void CFakeLiveCamera::SetTaskResult(CameraTask task, std::expected<void, CameraError> result)
{
    const std::scoped_lock lock{m_mutex};
    m_taskResults[task] = std::move(result);
}

void CFakeLiveCamera::SetValue(CameraSetting setting, const SettingValue& value)
{
    const std::scoped_lock lock{m_mutex};
    m_values[setting] = value;
}

void CFakeLiveCamera::SetFollower(CameraSetting written, CameraSetting follower, std::function<SettingValue(double writtenValue)> getValue)
{
    const std::scoped_lock lock{m_mutex};
    m_followers[written] = {.setting = follower, .getValue = std::move(getValue)};
}

void CFakeLiveCamera::SetShooting(ShootingSetup setup)
{
    const std::scoped_lock lock{m_mutex};
    m_shooting = std::move(setup);
}

void CFakeLiveCamera::SetClockSync(bool bOn)
{
    const std::scoped_lock lock{m_mutex};
    m_bClockSync = bOn;
}

void CFakeLiveCamera::SetClock(std::optional<std::string> clock)
{
    const std::scoped_lock lock{m_mutex};
    m_clock = std::move(clock);
}

void CFakeLiveCamera::SetBalanced(double red, double blue)
{
    const std::scoped_lock lock{m_mutex};
    m_balancedRed = red;
    m_balancedBlue = blue;
}

void CFakeLiveCamera::SetBalanceEnds(bool bEnds)
{
    const std::scoped_lock lock{m_mutex};
    m_bBalanceEnds = bEnds;
}

void CFakeLiveCamera::SetLostFrameCount(uint64_t lostCount)
{
    const std::scoped_lock lock{m_mutex};
    m_lostCount = lostCount;
}

void CFakeLiveCamera::SetAnswer(ImageAnswer answer)
{
    const std::scoped_lock lock{m_mutex};
    m_answer = std::move(answer);
}

void CFakeLiveCamera::SetSignalAnswer(std::optional<SignalAnswer> answer)
{
    const std::scoped_lock lock{m_mutex};
    m_signalAnswer = std::move(answer);
}

void CFakeLiveCamera::ReceiveSignal(std::chrono::steady_clock::time_point sentAt, int64_t exposureStartNs)
{
    const std::scoped_lock lock{m_mutex};
    if (!m_bConnected || !m_bResponding || m_mode != ShootingMode::OnSignal || !m_signalAnswer)
    {
        return;
    }

    // A camera writes the time at which its exposure ended.
    const int64_t exposureNs = std::llround(m_values.at(CameraSetting::Exposure).value * NS_PER_MS);
    m_signaledImage = {.cameraTimeNs = exposureStartNs + m_signalAnswer->lateness.count() + exposureNs, .receivedAt = sentAt + m_signalAnswer->arrivalTime, .size = m_signalAnswer->imageSize, .result = m_signalAnswer->result};
}

bool CFakeLiveCamera::SendFrame(const CameraFrame& frame)
{
    const std::scoped_lock lock{m_deliveryMutex};
    if (!m_onFrame)
    {
        return false;
    }

    m_onFrame(frame);
    return true;
}

const CameraDescriptor& CFakeLiveCamera::GetCamera() const noexcept
{
    return m_camera;
}

bool CFakeLiveCamera::IsInUse() const
{
    const std::scoped_lock lock{m_mutex};
    return m_bInUse;
}

bool CFakeLiveCamera::IsConnected() const
{
    const std::scoped_lock lock{m_mutex};
    return m_bConnected;
}

SettingValue CFakeLiveCamera::GetValue(CameraSetting setting) const
{
    const std::scoped_lock lock{m_mutex};
    return m_values.at(setting);
}

ShootingSetup CFakeLiveCamera::GetShooting() const
{
    const std::scoped_lock lock{m_mutex};
    return m_shooting;
}

int64_t CFakeLiveCamera::GetSignalDeviceKey() const
{
    const std::scoped_lock lock{m_mutex};
    return m_signalDeviceKey;
}

bool CFakeLiveCamera::IsClockSyncOn() const
{
    const std::scoped_lock lock{m_mutex};
    return m_bClockSync;
}

std::vector<std::string> CFakeLiveCamera::GetCalls() const
{
    const std::scoped_lock lock{m_mutex};
    return m_calls;
}

std::expected<std::unique_ptr<ILiveCamera>, CameraError> CFakeLiveCamera::Open(std::chrono::milliseconds timeout, const std::stop_token& stopToken)
{
    Record(std::format("Open {}", timeout));

    std::function<void(const std::stop_token& stopToken)> onOpen;
    std::function<void()> onOpened;
    {
        const std::scoped_lock lock{m_mutex};
        onOpen = m_onOpen;
        onOpened = m_onOpened;
    }

    if (onOpen)
    {
        onOpen(stopToken);
    }

    std::expected<std::unique_ptr<ILiveCamera>, CameraError> result = Connect(timeout, stopToken);
    if (onOpened)
    {
        onOpened();
    }

    return result;
}

std::expected<std::unique_ptr<ILiveCamera>, CameraError> CFakeLiveCamera::Connect(std::chrono::milliseconds timeout, const std::stop_token& stopToken)
{
    if (stopToken.stop_requested())
    {
        return std::unexpected{CameraError{.kind = CameraErrorKind::Stopped, .sCause = "stop requested"}};
    }

    const std::scoped_lock lock{m_mutex};
    if (!m_bResponding || m_openTime > timeout)
    {
        return MakeTimedOut("the camera did not answer in time");
    }

    if (m_bInUse || m_bConnected)
    {
        return MakeFailed("the camera is in use");
    }

    if (!m_openResult)
    {
        return std::unexpected{m_openResult.error()};
    }

    std::unique_ptr<ILiveCamera> pConnection = std::make_unique<CConnection>(*this, m_format);
    m_bConnected = true;
    m_lostCount = 0;
    m_mode.reset();
    return pConnection;
}

void CFakeLiveCamera::Record(const std::string& sCall)
{
    {
        const std::scoped_lock lock{m_mutex};
        m_calls.push_back(sCall);
    }

    if (m_onCall)
    {
        m_onCall(sCall);
    }
}
