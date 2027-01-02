#pragma once

#include <chrono>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

#include <spdlog/fwd.h>

#include "CameraConnection.h"
#include "CameraFailure.h"
#include "CameraInfo.h"

/**
 * @brief What a search for cameras found.
 */
struct HubSurvey
{
    std::vector<CameraInfo> cameras; ///< Cameras in no particular order, where one that several ports found appears once for each
    std::vector<NetworkPort> ports;  ///< Ports that found at least one camera
};

/**
 * @brief The cameras of all networks that this computer is in, which any thread may use. The camera SDK runs from the first search or connection until the hub is destroyed, which must not happen before all connections have ended.
 */
class CCameraHub final
{
public:
    /**
     * @param pLogger Logger for the progress of searches and cameras, and for failures that no caller learns of, never null
     */
    explicit CCameraHub(std::shared_ptr<spdlog::logger> pLogger);
    ~CCameraHub();

    CCameraHub(const CCameraHub&) = delete;
    CCameraHub& operator=(const CCameraHub&) = delete;
    CCameraHub(CCameraHub&&) = delete;
    CCameraHub& operator=(CCameraHub&&) = delete;

    /**
     * @brief Find the cameras on every network without connecting to any, without changing a setting or an IP address, and without interrupting the images of a connected one.
     * @param timeout Time after which the failure is `TimedOut`, noticed once the SDK function that is running has returned and no other thread uses the networks
     * @param stopToken Makes the failure `Stopped`, noticed at the same moments
     * @return The cameras and their ports, none of them when there is no camera, or the failure, which is not logged
     */
    [[nodiscard]] std::expected<HubSurvey, CameraFailure> Find(std::chrono::milliseconds timeout, std::stop_token stopToken);

    /**
     * @brief Connect to one camera without starting a capture and without changing any other camera.
     * @param sSerialNumber Serial number of the camera, which gets its address from `CAMERA_MAP` if this computer can reach it there and keeps every other setting
     * @param timeout Time to find the camera and to connect to it, after which no further attempt begins and the failure is `TimedOut`
     * @param stopToken Makes the failure `Stopped`, once the attempt that is under way has ended and no other thread uses the networks
     * @return The connection, never null, or the failure, which is not logged
     */
    [[nodiscard]] std::expected<std::unique_ptr<CCameraConnection>, CameraFailure> Open(const std::string& sSerialNumber, std::chrono::milliseconds timeout, std::stop_token stopToken);

    /**
     * @brief Wait until no other thread uses the networks, then make all cameras that wait `OnSignal` at some ports capture together, with one signal through each port right after the other.
     * @param portIds `NetworkPort::sId` of each port, at least one, in the order of their signals
     * @param onSending Runs once just before the first signal, or never when no port can send one, and gets that time on the clock of `GrabbedFrame::receivedAt`; it must return quickly, because other threads wait for the networks meanwhile, and not use this hub, which would wait forever
     * @return Nothing, or the failure, which is not logged and names each port that sent no signal; all others sent theirs
     */
    [[nodiscard]] std::expected<void, CameraFailure> SendSignals(std::span<const std::string> portIds, const std::function<void(std::chrono::steady_clock::time_point sentAt)>& onSending);

private:
    class CNetworks;

    const std::shared_ptr<spdlog::logger> m_pLogger;
    const std::unique_ptr<CNetworks> m_pNetworks;
};
