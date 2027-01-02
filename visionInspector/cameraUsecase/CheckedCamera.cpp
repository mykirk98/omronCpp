#include "CheckedCamera.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFormat.h"
#include "CameraFrame.h"
#include "CameraSettings.h"
#include "FrameFeed.h"
#include "ICameraSettingsObserver.h"
#include "IFrameObserver.h"
#include "ILiveCamera.h"
#include "ILogger.h"
#include "LogEvent.h"
#include "SettingRules.h"

/** @brief List the settings that a camera with these values has. */
static std::span<const CameraSetting> ListSettings(const CameraSettings& settings) noexcept
{
    // The exposure time comes first, because a long one leaves no time for a high frame rate.
    static constexpr std::array ALL{CameraSetting::Exposure, CameraSetting::Gain, CameraSetting::FrameRate, CameraSetting::BalanceRed, CameraSetting::BalanceBlue};
    static constexpr size_t GREY_COUNT = 3;
    return std::span{ALL}.first(settings.balance ? ALL.size() : GREY_COUNT);
}

/** @brief Get a setting to change it, which must be one of `ListSettings`. */
static SettingValue& GetMutableValue(CameraSettings& settings, CameraSetting setting) noexcept
{
    // The settings are not const here, so neither is a value among them.
    return const_cast<SettingValue&>(*tuning::FindValue(settings, setting));
}

/** @brief Replace when the camera captures by what it tells, or leave it when it does not tell. */
static std::expected<void, CameraError> ReadShooting(ILiveCamera& camera, ShootingSetup& shooting)
{
    return camera.ReadShooting().transform([&shooting](const ShootingSetup& setup) { shooting = setup; });
}

/** @brief Replace whether the camera matches its clock by what it tells, or leave it when it does not tell. */
static std::expected<void, CameraError> ReadClockSync(ILiveCamera& camera, bool& bClockSync)
{
    return camera.ReadClockSync().transform([&bClockSync](bool bOn) { bClockSync = bOn; });
}

/** @brief Replace each value by what the camera tells, up to the first one that it does not tell. */
static std::expected<void, CameraError> ReadSettings(ILiveCamera& camera, CameraSettings& settings)
{
    for (const CameraSetting setting : ListSettings(settings))
    {
        const std::expected<SettingValue, CameraError> value = camera.Read(setting);
        if (!value)
        {
            return std::unexpected{value.error()};
        }

        GetMutableValue(settings, setting) = *value;
    }

    return {};
}

/** @brief Tell whether the camera did not answer. It gets nothing more then, because every try costs the time that a person waits. */
template <typename Value>
static bool IsSilent(const std::expected<Value, CameraError>& result) noexcept
{
    return !result && result.error().kind == CameraErrorKind::TimedOut;
}

/** @brief Do the next thing with the camera, also when it refused the last one, but nothing more when it did not answer. */
template <typename Action>
static std::expected<void, CameraError> UnlessSilent(const std::expected<void, CameraError>& last, Action action)
{
    return IsSilent(last) ? last : action();
}

CCheckedCamera::CCheckedCamera(CameraDescriptor camera, std::unique_ptr<ILiveCamera> pCamera, const CameraObservers& observers, ILogger& logger, Values values)
    : m_camera{std::move(camera)},
      m_observers{observers},
      m_logger{logger},
      m_format{pCamera->GetFormat()},
      m_initial{values},
      m_current{std::move(values)},
      m_pCamera{std::move(pCamera)}
{
}

std::expected<std::unique_ptr<CCheckedCamera>, CameraError> CCheckedCamera::Create(const CameraDescriptor& camera, std::unique_ptr<ILiveCamera> pCamera, const CameraObservers& observers, ILogger& logger)
{
    Values values;
    if (pCamera->GetFormat().kind == PixelKind::Bayer8)
    {
        values.settings.balance.emplace();
    }

    const std::expected<void, CameraError> read = ReadShooting(*pCamera, values.shooting)
                                                      .and_then([&] { return ReadClockSync(*pCamera, values.bClockSync); })
                                                      .and_then([&] { return ReadSettings(*pCamera, values.settings); });
    if (!read)
    {
        return std::unexpected{read.error()};
    }

    std::unique_ptr<CCheckedCamera> pChecked{new CCheckedCamera{camera, std::move(pCamera), observers, logger, std::move(values)}};
    pChecked->Notify();
    return pChecked;
}

const CameraDescriptor& CCheckedCamera::GetCamera() const noexcept
{
    return m_camera;
}

const CameraFormat& CCheckedCamera::GetFormat() const noexcept
{
    return m_format;
}

const CameraSettings& CCheckedCamera::GetSettings() const noexcept
{
    return m_current.settings;
}

const CFrameFeed& CCheckedCamera::GetFeed() const noexcept
{
    return *m_pFeed;
}

std::expected<void, CameraError> CCheckedCamera::Change(CameraSetting setting, double value, ChangedBy by)
{
    const double before = tuning::FindValue(m_current.settings, setting)->value;
    std::expected<void, CameraError> result = Write(setting, value, by);
    if (!IsSilent(result))
    {
        // Also after a refusal, so that the screen shows what the camera uses.
        const std::expected<void, CameraError> read = ReadSettings(*m_pCamera, m_current.settings);
        if (result)
        {
            LogSetting(setting, before, by);
            result = read;
        }
    }

    Notify();
    return result;
}

std::expected<void, CameraError> CCheckedCamera::Shoot(ShootingMode mode)
{
    if (mode == ShootingMode::OnRequest)
    {
        if (std::expected<void, CameraError> stopped = StopBalance(); !stopped)
        {
            return stopped;
        }
    }

    m_bMayHaveSignalKeys = m_bMayHaveSignalKeys || mode == ShootingMode::OnSignal;

    // After Detach the connection can outlive this object and still bring an image, which then goes nowhere.
    FrameHandler onFrame = [pWeakFeed = std::weak_ptr{m_pFeed}, &observer = m_observers.frames, sSerialNumber = m_camera.sSerialNumber](const CameraFrame& frame) {
        if (const std::shared_ptr<CFrameFeed> pFeed = pWeakFeed.lock())
        {
            pFeed->Accept(frame);
            observer.OnFrame(sSerialNumber, frame.image);
        }
    };
    if (std::expected<void, CameraError> result = m_pCamera->Shoot(mode, mode == ShootingMode::Continuous ? std::move(onFrame) : FrameHandler{}); !result)
    {
        return result;
    }

    const ShootingSetup before = m_current.shooting;
    std::expected<void, CameraError> read = ReadShooting(*m_pCamera, m_current.shooting);
    LogShooting(before);
    // The camera shoots, also when it does not say how.
    return IsSilent(read) ? read : std::expected<void, CameraError>{};
}

std::expected<void, CameraError> CCheckedCamera::SyncClock()
{
    return m_current.bClockSync ? std::expected<void, CameraError>{} : WriteClockSync(true);
}

std::optional<std::string> CCheckedCamera::ReadClock()
{
    return m_pCamera->ReadClock().value_or(std::nullopt);
}

std::expected<void, CameraError> CCheckedCamera::RequestImage()
{
    return m_pCamera->RequestImage();
}

std::expected<CameraFrame, CameraError> CCheckedCamera::WaitForImage(std::chrono::milliseconds timeout)
{
    return m_pCamera->WaitForImage(timeout);
}

std::expected<void, CameraError> CCheckedCamera::StartBalance(std::chrono::steady_clock::time_point now)
{
    if (m_balance)
    {
        return {};
    }

    std::expected<void, CameraError> result = m_pCamera->StartWhiteBalance();
    // Without an answer the camera may have started all the same.
    m_bMayAdjustBalance = m_bMayAdjustBalance || result || IsSilent(result);
    if (result)
    {
        m_balance = {.startedAt = now, .before = *m_current.settings.balance};
    }

    Notify();
    return result;
}

BalanceProgress CCheckedCamera::PollBalance(std::chrono::steady_clock::time_point now)
{
    if (!m_balance)
    {
        return BalanceProgress::Idle;
    }

    const std::expected<bool, CameraError> running = m_pCamera->IsWhiteBalanceRunning();
    bool bSilent = IsSilent(running);
    if (running && !*running)
    {
        m_bMayAdjustBalance = false;
        const std::expected<void, CameraError> read = ReadSettings(*m_pCamera, m_current.settings);
        if (read)
        {
            EndBalance(m_balance->before);
            return BalanceProgress::Done;
        }

        bSilent = IsSilent(read);
    }

    if (now - m_balance->startedAt < BALANCE_TIMEOUT)
    {
        return BalanceProgress::Running;
    }

    if (!bSilent)
    {
        static_cast<void>(StopBalance());
    }
    if (m_balance)
    {
        EndBalance(m_balance->before);
    }

    return BalanceProgress::TimedOut;
}

std::expected<void, CameraError> CCheckedCamera::StopBalance()
{
    if (!m_balance && !m_bMayAdjustBalance)
    {
        return {};
    }

    const WhiteBalance before = m_balance ? m_balance->before : *m_current.settings.balance;
    std::expected<void, CameraError> result = StopAdjusting().and_then([this] { return ReadSettings(*m_pCamera, m_current.settings); });
    if (result)
    {
        EndBalance(before);
    }

    return result;
}

uint64_t CCheckedCamera::ReadLostCount()
{
    // A lost image shows when the next one arrives, so the time of that one counts and not the time of this call.
    const bool bShownLate = m_lostCountResetAt && m_pFeed->GetLastArrival() < *m_lostCountResetAt + LATE_LOSS_TIME;
    m_lostCount = m_pCamera->ReadLostFrameCount().value_or(m_lostCount);
    if (bShownLate)
    {
        m_lostCountAtReset = m_lostCount;
    }

    return m_lostCount - m_lostCountAtReset;
}

void CCheckedCamera::ResetLostCount(std::chrono::steady_clock::time_point now)
{
    static_cast<void>(ReadLostCount());
    m_lostCountAtReset = m_lostCount;
    m_lostCountResetAt = now;
}

bool CCheckedCamera::Restore()
{
    if (!m_pCamera)
    {
        return false;
    }

    const std::expected<void, CameraError> stopped = StopBalance();
    if (m_balance)
    {
        // The camera did not stop, but nobody will use this connection to try again.
        EndBalance(m_balance->before);
    }
    if (IsSilent(stopped))
    {
        return false;
    }

    const std::expected<void, CameraError> shooting = RestoreShooting();
    const std::expected<void, CameraError> clockSync = UnlessSilent(shooting, [this] { return RestoreClockSync(); });
    const std::expected<void, CameraError> frameRate = UnlessSilent(clockSync, [this] { return RestoreFrameRate(); });
    return stopped && shooting && clockSync && frameRate;
}

std::unique_ptr<ILiveCamera> CCheckedCamera::Detach()
{
    if (m_balance)
    {
        EndBalance(m_balance->before);
    }

    return std::move(m_pCamera);
}

NotResent CCheckedCamera::Reattach(std::unique_ptr<ILiveCamera> pCamera)
{
    m_pCamera = std::move(pCamera);
    m_format = m_pCamera->GetFormat();
    m_lostCount = 0;
    m_lostCountAtReset = 0;

    // A copy, because what the new connection tells replaces the values.
    const CameraSettings wanted = m_current.settings;
    NotResent notResent = SendAgain(wanted);
    Notify();
    return notResent;
}

NotResent CCheckedCamera::SendAgain(const CameraSettings& wanted)
{
    // A camera that kept its power refuses values for the white balance as long as it adjusts it.
    std::expected<void, CameraError> result = StopAdjusting();
    // A camera that was without power has other values now, which the log tells as those from before the change.
    result = UnlessSilent(result, [this] { return ReadShooting(*m_pCamera, m_current.shooting).and_then([this] { return ReadSettings(*m_pCamera, m_current.settings); }); });

    NotResent notResent;
    for (const CameraSetting setting : ListSettings(wanted))
    {
        result = UnlessSilent(result, [&] { return WriteBack(setting, tuning::FindValue(wanted, setting)->value); });
        if (!result)
        {
            notResent.settings.push_back(setting);
        }
    }

    result = UnlessSilent(result, [this] { return SyncClockAgain(); });
    notResent.bClockSync = !result;

    result = UnlessSilent(result, [this] { return Shoot(ShootingMode::Continuous); });
    result = UnlessSilent(result, [this] { return ReadSettings(*m_pCamera, m_current.settings); });
    notResent.used = m_current.settings;
    if (IsSilent(result))
    {
        // The connection is about to be lost again, and the next one needs the same values.
        m_current.settings = wanted;
    }

    return notResent;
}

std::expected<void, CameraError> CCheckedCamera::Write(CameraSetting setting, double value, ChangedBy by)
{
    std::expected<void, CameraError> result = m_pCamera->Write(setting, value);
    if (result)
    {
        GetMutableValue(m_current.settings, setting).value = value;
    }

    // Without an answer the camera may have taken the value of the program all the same, and has to get its own back.
    const bool bMayHaveChanged = result || (by == ChangedBy::Program && IsSilent(result));
    if (setting == CameraSetting::FrameRate && bMayHaveChanged && m_frameRateChangedBy != ChangedBy::User)
    {
        m_frameRateChangedBy = by;
    }

    return result;
}

std::expected<void, CameraError> CCheckedCamera::WriteBack(CameraSetting setting, double value)
{
    const double before = tuning::FindValue(m_current.settings, setting)->value;
    std::expected<void, CameraError> result = Write(setting, value, ChangedBy::Program);
    if (result)
    {
        // This tells the value that was sent, because it is not read again for the log alone.
        LogSetting(setting, before, ChangedBy::Program);
    }

    return result;
}

std::expected<void, CameraError> CCheckedCamera::SyncClockAgain()
{
    // A camera that was without power does not match its clock any more, but one that only lost its cable still does.
    const std::expected<void, CameraError> read = ReadClockSync(*m_pCamera, m_current.bClockSync);
    if (!read)
    {
        return read;
    }

    m_bMaySyncClock = m_current.bClockSync;
    return SyncClock();
}

std::expected<void, CameraError> CCheckedCamera::WriteClockSync(bool bOn)
{
    std::expected<void, CameraError> result = m_pCamera->WriteClockSync(bOn);
    if (result)
    {
        LogChange(tuning::CLOCK_SYNC_KEY, std::format("{}", m_current.bClockSync), std::format("{}", bOn), ChangedBy::Program);
        m_current.bClockSync = bOn;
    }

    // Without an answer the camera may have begun all the same.
    m_bMaySyncClock = result ? bOn : m_bMaySyncClock || IsSilent(result);
    return result;
}

std::expected<void, CameraError> CCheckedCamera::RestoreShooting()
{
    return m_pCamera->RestoreShooting(m_initial.shooting, m_bMayHaveSignalKeys).transform([this] { LogShooting(std::exchange(m_current.shooting, m_initial.shooting)); });
}

std::expected<void, CameraError> CCheckedCamera::RestoreClockSync()
{
    return m_initial.bClockSync || !m_bMaySyncClock ? std::expected<void, CameraError>{} : WriteClockSync(false);
}

std::expected<void, CameraError> CCheckedCamera::RestoreFrameRate()
{
    if (m_frameRateChangedBy != ChangedBy::Program)
    {
        return {};
    }

    // A person may have set an exposure time that is too long for the first frame rate. Without the program, the camera would have lowered it that far on its own.
    return WriteBack(CameraSetting::FrameRate, std::min(m_initial.settings.frameRate.value, m_current.settings.frameRate.maximum));
}

std::expected<void, CameraError> CCheckedCamera::StopAdjusting()
{
    if (!m_bMayAdjustBalance)
    {
        return {};
    }

    std::expected<void, CameraError> result = m_pCamera->StopWhiteBalance();
    m_bMayAdjustBalance = !result;
    return result;
}

void CCheckedCamera::EndBalance(WhiteBalance before)
{
    m_balance.reset();
    LogSetting(CameraSetting::BalanceRed, before.red.value, ChangedBy::User);
    LogSetting(CameraSetting::BalanceBlue, before.blue.value, ChangedBy::User);
    Notify();
}

void CCheckedCamera::LogSetting(CameraSetting setting, double before, ChangedBy by)
{
    LogChange(tuning::GetSettingKey(setting), std::format("{}", before), std::format("{}", tuning::FindValue(m_current.settings, setting)->value), by);
}

void CCheckedCamera::LogShooting(const ShootingSetup& before)
{
    const auto getText = [](const ShootingSetup& setup) { return std::format("{} {}", setup.sMode, setup.sSignalSource); };
    LogChange(tuning::SHOOTING_MODE_KEY, getText(before), getText(m_current.shooting), ChangedBy::Program);
}

void CCheckedCamera::LogChange(std::string_view name, const std::string& sFrom, const std::string& sTo, ChangedBy by)
{
    if (sFrom == sTo)
    {
        return;
    }

    const std::vector<LogField> fields{{.key = "camera", .sValue = GetCameraName(m_camera)},
                                       {.key = "name", .sValue = std::string{name}},
                                       {.key = "from", .sValue = sFrom},
                                       {.key = "to", .sValue = sTo},
                                       {.key = "by", .sValue = by == ChangedBy::User ? "user" : "program"}};
    LogEvent(m_logger, LogLevel::Info, "camera_value_changed", fields);
}

void CCheckedCamera::Notify()
{
    m_observers.settings.OnSettingsChanged(m_camera.sSerialNumber, m_current.settings, m_balance.has_value());
}
