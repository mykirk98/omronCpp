#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <stop_token>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "IConnectedCamera.h"

/**
 * @brief The cameras on the network, which the inspection workspace shares with the camera workspace. Only one of the two uses a camera at a time.
 */
class ICameraGateway
{
public:
    virtual ~ICameraGateway() = default;

    ICameraGateway(const ICameraGateway&) = delete;
    ICameraGateway& operator=(const ICameraGateway&) = delete;
    ICameraGateway(ICameraGateway&&) = delete;
    ICameraGateway& operator=(ICameraGateway&&) = delete;

    /**
     * @brief Find cameras for the lists of both workspaces, without connecting to any, changing a setting or an IP address, or interrupting the images of a connected one.
     * @param timeout Longest time to search, after which the error is `TimedOut`.
     * @param stopToken A stop ends the search in less than 3 seconds, and the error is `Stopped`.
     * @return Cameras in no particular order, where one may appear more than once, empty when there is none; or why the search failed.
     */
    [[nodiscard]] virtual std::expected<std::vector<CameraDescriptor>, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) = 0;

    /**
     * @brief Connect to one camera, or take it over with its values when the camera workspace is connected to it, so that from then on it captures only when it is asked to, and leave the others alone.
     * @param camera Camera to connect to.
     * @param timeout Longest time to try and to wait while the camera workspace connects to the camera, disconnects it or uses it, after which the error is `TimedOut`.
     * @param stopToken Checked while waiting and between one try and the next; after a stop the error is `Stopped`.
     * @return The connected camera, never null, or why it is not connected, which is `Failed` without waiting when the camera workspace lost its connection to it.
     */
    [[nodiscard]] virtual std::expected<std::unique_ptr<IConnectedCamera>, CameraError> Connect(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) = 0;

protected:
    ICameraGateway() = default;
};
