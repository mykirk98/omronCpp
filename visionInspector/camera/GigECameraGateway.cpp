#include "GigECameraGateway.h"

#include <chrono>
#include <expected>
#include <memory>
#include <stop_token>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>

#include "CameraConnection.h"
#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraFailure.h"
#include "CameraHub.h"
#include "CameraInfo.h"
#include "CameraValue.h"
#include "GrabbedFrame.h"
#include "IConnectedCamera.h"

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

static std::vector<CameraDescriptor> MakeDescriptors(const HubSurvey& survey)
{
    std::vector<CameraDescriptor> descriptors;
    for (const CameraInfo& camera : survey.cameras)
    {
        descriptors.push_back({.sSerialNumber = camera.sSerialNumber, .sModelName = camera.sModelName, .sTableName = camera.sTableName});
    }

    return descriptors;
}

namespace
{
/**
 * @brief A camera that the camera code of `devices/` is connected to.
 */
class CGigEConnectedCamera final : public IConnectedCamera
{
public:
    /**
     * @param pConnection Connection to the camera, never null.
     */
    explicit CGigEConnectedCamera(std::unique_ptr<CCameraConnection> pConnection) noexcept
        : m_pConnection{std::move(pConnection)}
    {
    }

    [[nodiscard]] std::expected<void, CameraError> RequestImage() override
    {
        return m_pConnection->Trigger().transform_error(MakeError);
    }

    [[nodiscard]] std::expected<cv::Mat, CameraError> WaitForImage(std::chrono::milliseconds timeout) override
    {
        return m_pConnection->WaitForImage(timeout).transform([](const GrabbedFrame& frame) { return frame.image; }).transform_error(MakeError);
    }

private:
    const std::unique_ptr<CCameraConnection> m_pConnection;
};
} // namespace

CGigECameraGateway::CGigECameraGateway(std::shared_ptr<spdlog::logger> pLogger)
    : m_pHub{std::make_unique<CCameraHub>(std::move(pLogger))}
{
}

CGigECameraGateway::~CGigECameraGateway() = default;

std::expected<std::vector<CameraDescriptor>, CameraError> CGigECameraGateway::Find(std::chrono::milliseconds timeout, std::stop_token stopToken)
{
    return m_pHub->Find(timeout, std::move(stopToken)).transform(MakeDescriptors).transform_error(MakeError);
}

std::expected<std::unique_ptr<IConnectedCamera>, CameraError> CGigECameraGateway::Connect(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken)
{
    std::expected<std::unique_ptr<CCameraConnection>, CameraFailure> connection = m_pHub->Open(camera.sSerialNumber, timeout, std::move(stopToken));
    if (!connection)
    {
        return std::unexpected{MakeError(connection.error())};
    }
    if (const std::expected<void, CameraFailure> started = (*connection)->Start(CaptureMode::OnRequest, {}); !started)
    {
        return std::unexpected{MakeError(started.error())};
    }

    return std::make_unique<CGigEConnectedCamera>(std::move(*connection));
}
