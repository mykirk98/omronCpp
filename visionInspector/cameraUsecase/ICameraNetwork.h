#pragma once

#include <chrono>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <stop_token>
#include <string>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "ILiveCamera.h"
#include "NetworkSurvey.h"

/**
 * @brief A function that gets the time just before the first signal is sent, on the clock of `CameraFrame::receivedAt`.
 */
using SignalHandler = std::function<void(std::chrono::steady_clock::time_point sentAt)>;

/**
 * @brief Every camera that the computer can reach. Several threads may use one object at once, and connecting lets the others go on between one try and the next.
 */
class ICameraNetwork
{
public:
    virtual ~ICameraNetwork() = default;

    ICameraNetwork(const ICameraNetwork&) = delete;
    ICameraNetwork& operator=(const ICameraNetwork&) = delete;
    ICameraNetwork(ICameraNetwork&&) = delete;
    ICameraNetwork& operator=(ICameraNetwork&&) = delete;

    /**
     * @brief Find cameras without connecting to any, changing a setting or an IP address, or interrupting the images of a connected one.
     * @param timeout Longest time to search, after which the error is `TimedOut`.
     * @param stopToken A stop ends the search in less than 3 seconds, and the error is `Stopped`.
     * @return Cameras with their ports, both empty when there is none, or why the search failed.
     */
    [[nodiscard]] virtual std::expected<NetworkSurvey, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) = 0;

    /**
     * @brief Connect to one camera without receiving images yet, change nothing in it but its IP address when that is needed, and leave the others alone.
     * @param camera Camera to connect to.
     * @param timeout Longest time to try, after which the error is `TimedOut`.
     * @param stopToken Checked between one try and the next; after a stop the error is `Stopped`.
     * @return The connected camera, never null, which must be destroyed before this object, or why it is not connected.
     */
    [[nodiscard]] virtual std::expected<std::unique_ptr<ILiveCamera>, CameraError> Open(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) = 0;

    /**
     * @brief Wait until no other thread searches or connects, then let all cameras that shoot `OnSignal` at some ports capture together, with one signal through each port right after the other.
     * @param portIds `PortInfo::sId` of each port, at least one, in the order of their signals.
     * @param onSending Called once just before the first signal, or never when no port can send one; it must return quickly, because other threads wait meanwhile, and not use this object, which would wait forever.
     * @return Nothing, or why a port sent no signal, in which case all ports that can send one still did.
     */
    [[nodiscard]] virtual std::expected<void, CameraError> SendSignals(std::span<const std::string> portIds, const SignalHandler& onSending) = 0;

protected:
    ICameraNetwork() = default;
};
