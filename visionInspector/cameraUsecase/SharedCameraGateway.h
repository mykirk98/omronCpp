#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <stop_token>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "ICameraGateway.h"
#include "IConnectedCamera.h"

class CCameraNoticeBoard;
class CCameraRoster;
class ICameraNetwork;
class ILogger;

/**
 * @brief Gives the inspection workspace the cameras of the camera workspace, one of which only one of the two uses at a time. Several threads may use one object at once.
 */
class CSharedCameraGateway final : public ICameraGateway
{
public:
    /**
     * @param network Finds the cameras and connects to those that are not checked; must outlive this object and every camera from `Connect`, as all others must.
     * @param roster List of the cameras, which both workspaces show.
     * @param notices Tells the camera workspace that there is no camera.
     * @param logger Gets a line when the inspection got a camera, one when it gave the camera back, and none for a search or connection that failed, because the caller logs that.
     */
    CSharedCameraGateway(ICameraNetwork& network, CCameraRoster& roster, CCameraNoticeBoard& notices, ILogger& logger);

    /**
     * @brief Put what was found into the list, which is nothing after a failure, and show or remove `CameraNotFound`, but leave both as they are after a stop.
     */
    [[nodiscard]] std::expected<std::vector<CameraDescriptor>, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) override;

    /**
     * @brief Borrow a checked camera, or connect to one that is not checked in the time that the waiting left, and give it back even when it fails or does not answer any more.
     */
    [[nodiscard]] std::expected<std::unique_ptr<IConnectedCamera>, CameraError> Connect(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) override;

private:
    /** @brief Connect to a camera to which the camera workspace is not connected. */
    [[nodiscard]] std::expected<std::unique_ptr<IConnectedCamera>, CameraError> ConnectToUnchecked(const CameraDescriptor& camera, std::chrono::steady_clock::time_point deadline, std::stop_token stopToken);

    ICameraNetwork& m_network;
    CCameraRoster& m_roster;
    CCameraNoticeBoard& m_notices;
    ILogger& m_logger;
};
