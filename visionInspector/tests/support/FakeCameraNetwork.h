#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "FakeLiveCamera.h"
#include "ICameraNetwork.h"
#include "ILiveCamera.h"
#include "NetworkSurvey.h"

/**
 * @brief Nine cameras on two ports in memory, with the serial numbers `SERIAL1` to `SERIAL9` in the order of their names. It must outlive the connected cameras that it gives.
 */
class CFakeCameraNetwork final : public ICameraNetwork
{
public:
    CFakeCameraNetwork();

    /**
     * @brief Get a camera to tell it what to do or to see what was done with it.
     * @param sSerialNumber Serial number of the camera.
     * @return The camera, whether it is connected or not.
     * @throws std::out_of_range There is no camera with that serial number.
     */
    [[nodiscard]] CFakeLiveCamera& GetCamera(const std::string& sSerialNumber);

    /**
     * @brief Tell what a search finds at first, to change it for `SetFindResult`.
     * @return All cameras and ports, not in the order of their names.
     */
    [[nodiscard]] static NetworkSurvey GetSurvey();

    /**
     * @brief Set what a search gives from now on.
     * @param result What it finds, where a camera is also in use when `CFakeLiveCamera::SetInUse` says so, or why it fails.
     */
    void SetFindResult(std::expected<NetworkSurvey, CameraError> result);

    /**
     * @brief Set how long a search takes, so that a shorter time limit ends with `TimedOut`.
     * @param findTime Time that a search takes from now on, 0 at first; nobody really waits for it.
     */
    void SetFindTime(std::chrono::milliseconds findTime);

    /**
     * @brief Run code in the middle of every search, such as code that waits, requests a stop or throws.
     * @param onFind Gets the stop token on the thread that searches, before the token is checked.
     */
    void SetOnFind(std::function<void(const std::stop_token& stopToken)> onFind);

    /**
     * @brief Set whether a port can send a signal from now on, where `SendSignals` still sends those of the other ports when it cannot.
     * @param sPortId ID of a port that `GetSurvey` tells.
     * @param result Nothing when it can, or why not.
     * @throws std::out_of_range There is no port with that ID.
     */
    void SetSignalResult(const std::string& sPortId, std::expected<void, CameraError> result);

    /**
     * @brief Tell what the code under test did so far.
     * @return One line for each call in their order, such as `Find 30000ms` or, with the ports in the order of their signals, `SendSignals adapter-b adapter-a`, and for a call on a camera with its serial number in front, such as `SERIAL1 Shoot Continuous`.
     */
    [[nodiscard]] std::vector<std::string> GetCalls() const;

    [[nodiscard]] std::expected<NetworkSurvey, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) override;

    [[nodiscard]] std::expected<std::unique_ptr<ILiveCamera>, CameraError> Open(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) override;

    /**
     * @brief Send the signals to the cameras of each port that `GetSurvey` tells, which start their exposure together at a time on a clock that only the cameras of that port share.
     */
    [[nodiscard]] std::expected<void, CameraError> SendSignals(std::span<const std::string> portIds, const SignalHandler& onSending) override;

private:
    /** @brief A port that can send signals. */
    struct SignalPort
    {
        int64_t clockNs = 0;                     ///< Time at which its cameras start their exposure for the next signal, in ns of their clock
        std::expected<void, CameraError> result; ///< Whether it can send one
    };

    /** @brief Tell when the cameras of a port start their exposure for the signal that is sent now, or why the port does not send one. */
    [[nodiscard]] std::expected<int64_t, CameraError> TakeExposureStart(const std::string& sPortId);

    void Record(std::string sCall);

    mutable std::mutex m_mutex; // Guards everything but the cameras, which guard themselves.
    std::vector<std::string> m_calls;
    std::expected<NetworkSurvey, CameraError> m_findResult;
    std::chrono::milliseconds m_findTime{0};
    std::function<void(const std::stop_token& stopToken)> m_onFind;
    std::map<std::string, SignalPort> m_signalPorts;  // By ID.
    std::map<std::string, CFakeLiveCamera> m_cameras; // By serial number. The map does not change after the constructor.
};
