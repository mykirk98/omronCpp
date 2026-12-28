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
 * @brief Finds the cameras on the network and connects to one of them.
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
     * @brief Find cameras without connecting to any and without changing a setting or an IP address.
     * @param timeout Longest time to search, after which the error is `TimedOut`.
     * @param stopToken A stop ends the search in less than 3 seconds, and the error is `Stopped`.
     * @return Cameras in no particular order, where one may appear more than once, empty when there is none; or why the search failed.
     */
    [[nodiscard]] virtual std::expected<std::vector<CameraDescriptor>, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) = 0;

    /**
     * @brief Connect to one camera, which from then on captures only when it is asked to, and leave the others alone.
     * @param camera Camera to connect to.
     * @param timeout Longest time to try, after which the error is `TimedOut`.
     * @param stopToken Checked between one try and the next; after a stop the error is `Stopped`.
     * @return The connected camera, never null, or why it is not connected.
     */
    [[nodiscard]] virtual std::expected<std::unique_ptr<IConnectedCamera>, CameraError> Connect(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) = 0;

protected:
    ICameraGateway() = default;
};
