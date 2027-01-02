#include "FakeCameraNetwork.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFormat.h"
#include "CameraSettings.h"
#include "FakeLiveCamera.h"
#include "ICameraNetwork.h"
#include "ILiveCamera.h"
#include "NetworkSurvey.h"

namespace
{
/**
 * @brief A model of camera, with the sizes and speeds of a real one.
 */
struct CameraModel
{
    std::string_view name;   ///< Name of the model
    CameraFormat format;     ///< Format of its images
    double fastestFrameRate; ///< Images per second that it can send, which it does at first
    double balanceMaximum;   ///< Largest value of its white balance
};

/**
 * @brief A camera of the network.
 */
struct CameraPlan
{
    std::string_view serialNumber; ///< Serial number
    std::string_view tableName;    ///< Name in the camera table, empty for a camera that is not in it
    std::string_view portId;       ///< Port that it is found on
    const CameraModel& model;      ///< Its model
};

/**
 * @brief What a signal does at a port.
 */
struct PortExposure
{
    std::string sPortId; ///< ID of the port
    int64_t startNs;     ///< Time at which its cameras start their exposure, in ns of their clock
};
} // namespace

static const CameraModel GREY_1MP{.name = "MODEL-1M", .format = {.iWidth = 1440, .iHeight = 1080, .kind = PixelKind::Mono8, .sPixelFormat = "Mono8", .bytesPerFrame = 1'555'200}, .fastestFrameRate = 70.78, .balanceMaximum = 255.0};
static const CameraModel GREY_5MP{.name = "MODEL-5M", .format = {.iWidth = 2448, .iHeight = 2048, .kind = PixelKind::Mono8, .sPixelFormat = "Mono8", .bytesPerFrame = 5'013'504}, .fastestFrameRate = 21.95, .balanceMaximum = 255.0};
static const CameraModel COLOR_5MP{.name = "MODEL-5C", .format = {.iWidth = 2448, .iHeight = 2048, .kind = PixelKind::Bayer8, .sPixelFormat = "BayerRG8", .bytesPerFrame = 5'013'504}, .fastestFrameRate = 21.95, .balanceMaximum = 959.0};
static const CameraModel COLOR_12MP{.name = "MODEL-12C", .format = {.iWidth = 4096, .iHeight = 3000, .kind = PixelKind::Bayer8, .sPixelFormat = "BayerRG8", .bytesPerFrame = 12'288'000}, .fastestFrameRate = 8.96, .balanceMaximum = 255.0};

// The ids come in another order than the names, so a test sees which of the two gives a port its number.
static constexpr std::string_view FIRST_PORT_ID = "adapter-b";
static constexpr std::string_view SECOND_PORT_ID = "adapter-a";

// As many digits as the clock of a real camera has, which a floating-point number cannot hold.
static constexpr int64_t FIRST_PORT_CLOCK_NS = 1'798'900'123'456'789'012;
static constexpr int64_t SECOND_PORT_CLOCK_NS = 1'700'000'987'654'321'098;
static constexpr int64_t TIME_BETWEEN_SIGNALS_NS = 1'000'000'000;

// In the order in which a search finds them, which is not that of their names. The serial numbers are in the order of the names.
static const std::array<CameraPlan, 9> CAMERAS{{
    {.serialNumber = "SERIAL7", .tableName = "12MP_2", .portId = SECOND_PORT_ID, .model = COLOR_12MP},
    {.serialNumber = "SERIAL3", .tableName = "5MP_1", .portId = FIRST_PORT_ID, .model = COLOR_5MP},
    {.serialNumber = "SERIAL9", .tableName = "", .portId = SECOND_PORT_ID, .model = GREY_1MP},
    {.serialNumber = "SERIAL5", .tableName = "5MP_10", .portId = FIRST_PORT_ID, .model = GREY_5MP},
    {.serialNumber = "SERIAL1", .tableName = "1MP_1", .portId = FIRST_PORT_ID, .model = GREY_1MP},
    {.serialNumber = "SERIAL6", .tableName = "12MP_1", .portId = SECOND_PORT_ID, .model = COLOR_12MP},
    {.serialNumber = "SERIAL2", .tableName = "1MP_2", .portId = FIRST_PORT_ID, .model = GREY_1MP},
    {.serialNumber = "SERIAL8", .tableName = "", .portId = SECOND_PORT_ID, .model = GREY_1MP},
    {.serialNumber = "SERIAL4", .tableName = "5MP_2", .portId = FIRST_PORT_ID, .model = COLOR_5MP},
}};

/** @brief Get the names of a camera. */
static CameraDescriptor MakeDescriptor(const CameraPlan& plan)
{
    return {.sSerialNumber = std::string{plan.serialNumber}, .sModelName = std::string{plan.model.name}, .sTableName = std::string{plan.tableName}};
}

/** @brief Give a signal to every camera of a port. */
static void SendSignal(CFakeCameraNetwork& network, const PortExposure& exposure, std::chrono::steady_clock::time_point sentAt)
{
    for (const CameraPlan& plan : CAMERAS)
    {
        if (plan.portId == exposure.sPortId)
        {
            network.GetCamera(std::string{plan.serialNumber}).ReceiveSignal(sentAt, exposure.startNs);
        }
    }
}

CFakeCameraNetwork::CFakeCameraNetwork()
    : m_findResult{GetSurvey()},
      m_signalPorts{{std::string{FIRST_PORT_ID}, {.clockNs = FIRST_PORT_CLOCK_NS}}, {std::string{SECOND_PORT_ID}, {.clockNs = SECOND_PORT_CLOCK_NS}}}
{
    for (const CameraPlan& plan : CAMERAS)
    {
        const std::string sSerialNumber{plan.serialNumber};
        CFakeLiveCamera& camera = m_cameras.try_emplace(sSerialNumber, MakeDescriptor(plan), plan.model.format, [this, sSerialNumber](const std::string& sCall) { Record(std::format("{} {}", sSerialNumber, sCall)); })
                                      .first->second;
        camera.SetValue(CameraSetting::FrameRate, {.value = plan.model.fastestFrameRate, .minimum = 0.06, .maximum = plan.model.fastestFrameRate});
        camera.SetValue(CameraSetting::BalanceRed, {.value = 24.0, .minimum = 0.0, .maximum = plan.model.balanceMaximum});
        camera.SetValue(CameraSetting::BalanceBlue, {.value = 94.0, .minimum = 0.0, .maximum = plan.model.balanceMaximum});
    }
}

CFakeLiveCamera& CFakeCameraNetwork::GetCamera(const std::string& sSerialNumber)
{
    return m_cameras.at(sSerialNumber);
}

NetworkSurvey CFakeCameraNetwork::GetSurvey()
{
    NetworkSurvey survey{.cameras = {},
                         .ports = {{.sId = std::string{SECOND_PORT_ID}, .sName = "en7", .linkBitsPerSecond = 1'000'000'000},
                                   {.sId = std::string{FIRST_PORT_ID}, .sName = "en5", .linkBitsPerSecond = 1'000'000'000}}};
    for (const CameraPlan& plan : CAMERAS)
    {
        survey.cameras.push_back({.camera = MakeDescriptor(plan), .sPortId = std::string{plan.portId}});
    }

    return survey;
}

void CFakeCameraNetwork::SetFindResult(std::expected<NetworkSurvey, CameraError> result)
{
    const std::scoped_lock lock{m_mutex};
    m_findResult = std::move(result);
}

void CFakeCameraNetwork::SetFindTime(std::chrono::milliseconds findTime)
{
    const std::scoped_lock lock{m_mutex};
    m_findTime = findTime;
}

void CFakeCameraNetwork::SetOnFind(std::function<void(const std::stop_token& stopToken)> onFind)
{
    const std::scoped_lock lock{m_mutex};
    m_onFind = std::move(onFind);
}

void CFakeCameraNetwork::SetSignalResult(const std::string& sPortId, std::expected<void, CameraError> result)
{
    const std::scoped_lock lock{m_mutex};
    m_signalPorts.at(sPortId).result = std::move(result);
}

std::vector<std::string> CFakeCameraNetwork::GetCalls() const
{
    const std::scoped_lock lock{m_mutex};
    return m_calls;
}

std::expected<NetworkSurvey, CameraError> CFakeCameraNetwork::Find(std::chrono::milliseconds timeout, std::stop_token stopToken)
{
    Record(std::format("Find {}", timeout));

    std::function<void(const std::stop_token& stopToken)> onFind;
    {
        const std::scoped_lock lock{m_mutex};
        onFind = m_onFind;
    }
    if (onFind)
    {
        onFind(stopToken);
    }

    if (stopToken.stop_requested())
    {
        return std::unexpected{CameraError{.kind = CameraErrorKind::Stopped, .sCause = "stop requested"}};
    }

    const std::scoped_lock lock{m_mutex};
    if (m_findTime > timeout)
    {
        return std::unexpected{CameraError{.kind = CameraErrorKind::TimedOut, .sCause = "the search took too long"}};
    }

    std::expected<NetworkSurvey, CameraError> result = m_findResult;
    if (result)
    {
        for (FoundCamera& found : result->cameras)
        {
            const auto camera = m_cameras.find(found.camera.sSerialNumber);
            found.bInUse = found.bInUse || (camera != m_cameras.end() && camera->second.IsInUse());
        }
    }

    return result;
}

std::expected<std::unique_ptr<ILiveCamera>, CameraError> CFakeCameraNetwork::Open(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken)
{
    const auto found = m_cameras.find(camera.sSerialNumber);
    if (found == m_cameras.end())
    {
        Record(std::format("{} Open {}", camera.sSerialNumber, timeout));
        return std::unexpected{CameraError{.kind = CameraErrorKind::Failed, .sCause = "no such camera"}};
    }

    return found->second.Open(timeout, stopToken);
}

std::expected<void, CameraError> CFakeCameraNetwork::SendSignals(std::span<const std::string> portIds, const SignalHandler& onSending)
{
    std::string sCall = "SendSignals";
    for (const std::string& sPortId : portIds)
    {
        sCall += " " + sPortId;
    }
    Record(std::move(sCall));

    std::expected<void, CameraError> result;
    std::vector<PortExposure> exposures;
    for (const std::string& sPortId : portIds)
    {
        const std::expected<int64_t, CameraError> startNs = TakeExposureStart(sPortId);
        if (startNs)
        {
            exposures.push_back({.sPortId = sPortId, .startNs = *startNs});
        }
        else if (result)
        {
            result = std::unexpected{startNs.error()};
        }
    }
    if (exposures.empty())
    {
        return result;
    }

    const std::chrono::steady_clock::time_point sentAt = std::chrono::steady_clock::now();
    onSending(sentAt);
    for (const PortExposure& exposure : exposures)
    {
        SendSignal(*this, exposure, sentAt);
    }

    return result;
}

std::expected<int64_t, CameraError> CFakeCameraNetwork::TakeExposureStart(const std::string& sPortId)
{
    const std::scoped_lock lock{m_mutex};
    const auto found = m_signalPorts.find(sPortId);
    if (found == m_signalPorts.end())
    {
        return std::unexpected{CameraError{.kind = CameraErrorKind::Failed, .sCause = "no such port"}};
    }

    return found->second.result.transform([&port = found->second] { return std::exchange(port.clockNs, port.clockNs + TIME_BETWEEN_SIGNALS_NS); });
}

void CFakeCameraNetwork::Record(std::string sCall)
{
    const std::scoped_lock lock{m_mutex};
    m_calls.push_back(std::move(sCall));
}
