#include "GigECameraNetwork.h"

#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <utility>

#include "CameraConnection.h"
#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFailure.h"
#include "CameraFormat.h"
#include "CameraFrame.h"
#include "CameraHub.h"
#include "CameraInfo.h"
#include "CameraSettings.h"
#include "CameraValue.h"
#include "GrabbedFrame.h"
#include "ILiveCamera.h"
#include "NetworkSurvey.h"

static CameraErrorKind GetErrorKind(CameraFailureKind kind) noexcept
{
    switch (kind)
    {
    case CameraFailureKind::TimedOut:
        return CameraErrorKind::TimedOut;
    case CameraFailureKind::Stopped:
        return CameraErrorKind::Stopped;
    case CameraFailureKind::Failed:
        return CameraErrorKind::Failed;
    }

    return CameraErrorKind::Failed;
}

static CameraError MakeError(const CameraFailure& failure)
{
    return {.kind = GetErrorKind(failure.kind), .sCause = failure.sCause};
}

static NetworkSurvey MakeSurvey(const HubSurvey& found)
{
    NetworkSurvey survey;
    for (const CameraInfo& camera : found.cameras)
    {
        survey.cameras.push_back({.camera = {.sSerialNumber = camera.sSerialNumber, .sModelName = camera.sModelName, .sTableName = camera.sTableName}, .sPortId = camera.sPortId, .bInUse = camera.bInUse});
    }
    for (const NetworkPort& port : found.ports)
    {
        survey.ports.push_back({.sId = port.sId, .sName = port.sName, .linkBitsPerSecond = port.linkBitsPerSecond});
    }

    return survey;
}

static PixelKind GetPixelKind(PixelClass pixelClass) noexcept
{
    switch (pixelClass)
    {
    case PixelClass::Mono8:
        return PixelKind::Mono8;
    case PixelClass::Bayer8:
        return PixelKind::Bayer8;
    case PixelClass::Other:
        return PixelKind::Other;
    }

    return PixelKind::Other;
}

static CameraFormat MakeFormat(const ImageFormat& format)
{
    return {.iWidth = format.iWidth, .iHeight = format.iHeight, .kind = GetPixelKind(format.pixelClass), .sPixelFormat = format.sPixelFormat, .bytesPerFrame = format.bytesPerFrame};
}

static CameraValueId GetValueId(CameraSetting setting) noexcept
{
    switch (setting)
    {
    case CameraSetting::Exposure:
        return CameraValueId::ExposureMs;
    case CameraSetting::Gain:
        return CameraValueId::GainDb;
    case CameraSetting::FrameRate:
        return CameraValueId::FrameRate;
    case CameraSetting::BalanceRed:
        return CameraValueId::BalanceRed;
    case CameraSetting::BalanceBlue:
        return CameraValueId::BalanceBlue;
    }

    return CameraValueId::ExposureMs;
}

static SettingValue MakeSettingValue(const CameraValueState& state) noexcept
{
    return {.value = state.value, .minimum = state.minimum, .maximum = state.maximum};
}

static CaptureMode GetCaptureMode(ShootingMode mode) noexcept
{
    switch (mode)
    {
    case ShootingMode::Continuous:
        return CaptureMode::Continuous;
    case ShootingMode::OnRequest:
        return CaptureMode::OnRequest;
    case ShootingMode::OnSignal:
        return CaptureMode::OnSignal;
    }

    return CaptureMode::OnRequest;
}

static ShootingSetup MakeShootingSetup(const TriggerState& trigger)
{
    return {.sMode = trigger.sMode, .sSignalSource = trigger.sSource, .signalGroupKey = trigger.groupKey, .signalGroupMask = trigger.groupMask};
}

static TriggerState MakeTrigger(const ShootingSetup& setup)
{
    return {.sMode = setup.sMode, .sSource = setup.sSignalSource, .groupKey = setup.signalGroupKey, .groupMask = setup.signalGroupMask};
}

static CameraFrame MakeFrame(const GrabbedFrame& frame)
{
    return {.image = frame.image, .cameraTimeNs = frame.timestampNs, .receivedAt = frame.receivedAt};
}

namespace
{
/**
 * @brief A camera that the camera code of `devices/` is connected to.
 */
class CGigELiveCamera final : public ILiveCamera
{
public:
    /**
     * @param pConnection Connection to the camera, never null.
     */
    explicit CGigELiveCamera(std::unique_ptr<CCameraConnection> pConnection)
        : m_pConnection{std::move(pConnection)},
          m_format{MakeFormat(m_pConnection->GetFormat())}
    {
    }

    [[nodiscard]] const CameraFormat& GetFormat() const noexcept override
    {
        return m_format;
    }

    [[nodiscard]] std::expected<SettingValue, CameraError> Read(CameraSetting setting) override
    {
        return m_pConnection->ReadValue(GetValueId(setting)).transform(MakeSettingValue).transform_error(MakeError);
    }

    [[nodiscard]] std::expected<void, CameraError> Write(CameraSetting setting, double value) override
    {
        return m_pConnection->WriteValue(GetValueId(setting), value).transform_error(MakeError);
    }

    [[nodiscard]] std::expected<void, CameraError> StartWhiteBalance() override
    {
        return m_pConnection->StartWhiteBalance().transform_error(MakeError);
    }

    [[nodiscard]] std::expected<bool, CameraError> IsWhiteBalanceRunning() override
    {
        return m_pConnection->IsWhiteBalanceRunning().transform_error(MakeError);
    }

    [[nodiscard]] std::expected<void, CameraError> StopWhiteBalance() override
    {
        return m_pConnection->StopWhiteBalance().transform_error(MakeError);
    }

    [[nodiscard]] std::expected<ShootingSetup, CameraError> ReadShooting() override
    {
        return m_pConnection->ReadTrigger().transform(MakeShootingSetup).transform_error(MakeError);
    }

    [[nodiscard]] std::expected<void, CameraError> RestoreShooting(const ShootingSetup& setup, bool bSignalKeys) override
    {
        return m_pConnection->WriteTrigger(MakeTrigger(setup), bSignalKeys).transform_error(MakeError);
    }

    [[nodiscard]] std::expected<bool, CameraError> ReadClockSync() override
    {
        return m_pConnection->ReadClockSync().transform_error(MakeError);
    }

    [[nodiscard]] std::expected<void, CameraError> WriteClockSync(bool bOn) override
    {
        return m_pConnection->WriteClockSync(bOn).transform_error(MakeError);
    }

    [[nodiscard]] std::expected<std::optional<std::string>, CameraError> ReadClock() override
    {
        return m_pConnection->ReadClock().transform_error(MakeError);
    }

    [[nodiscard]] std::expected<void, CameraError> Shoot(ShootingMode mode, FrameHandler onFrame) override
    {
        return m_pConnection->Start(GetCaptureMode(mode), [onFrame = std::move(onFrame)](const GrabbedFrame& frame) { onFrame(MakeFrame(frame)); }).transform_error(MakeError);
    }

    [[nodiscard]] std::expected<void, CameraError> RequestImage() override
    {
        return m_pConnection->Trigger().transform_error(MakeError);
    }

    [[nodiscard]] std::expected<CameraFrame, CameraError> WaitForImage(std::chrono::milliseconds timeout) override
    {
        return m_pConnection->WaitForImage(timeout).transform(MakeFrame).transform_error(MakeError);
    }

    [[nodiscard]] std::expected<uint64_t, CameraError> ReadLostFrameCount() override
    {
        return m_pConnection->ReadLostFrameCount().transform_error(MakeError);
    }

private:
    const std::unique_ptr<CCameraConnection> m_pConnection;
    const CameraFormat m_format;
};
} // namespace

static std::unique_ptr<ILiveCamera> MakeLiveCamera(std::unique_ptr<CCameraConnection> pConnection)
{
    return std::make_unique<CGigELiveCamera>(std::move(pConnection));
}

CGigECameraNetwork::CGigECameraNetwork(std::shared_ptr<spdlog::logger> pLogger)
    : m_pHub{std::make_unique<CCameraHub>(std::move(pLogger))}
{
}

CGigECameraNetwork::~CGigECameraNetwork() = default;

std::expected<NetworkSurvey, CameraError> CGigECameraNetwork::Find(std::chrono::milliseconds timeout, std::stop_token stopToken)
{
    return m_pHub->Find(timeout, std::move(stopToken)).transform(MakeSurvey).transform_error(MakeError);
}

std::expected<std::unique_ptr<ILiveCamera>, CameraError> CGigECameraNetwork::Open(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken)
{
    return m_pHub->Open(camera.sSerialNumber, timeout, std::move(stopToken)).transform(MakeLiveCamera).transform_error(MakeError);
}

std::expected<void, CameraError> CGigECameraNetwork::SendSignals(std::span<const std::string> portIds, const SignalHandler& onSending)
{
    return m_pHub->SendSignals(portIds, onSending).transform_error(MakeError);
}
