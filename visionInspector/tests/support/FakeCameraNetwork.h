#pragma once

#include <chrono>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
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
     * @brief Tell what the code under test did so far.
     * @return One line for each call in their order, such as `Find 30000ms`, and for a call on a camera with its serial number in front, such as `SERIAL1 Shoot Continuous`.
     */
    [[nodiscard]] std::vector<std::string> GetCalls() const;

    [[nodiscard]] std::expected<NetworkSurvey, CameraError> Find(std::chrono::milliseconds timeout, std::stop_token stopToken) override;

    [[nodiscard]] std::expected<std::unique_ptr<ILiveCamera>, CameraError> Open(const CameraDescriptor& camera, std::chrono::milliseconds timeout, std::stop_token stopToken) override;

private:
    void Record(std::string sCall);

    mutable std::mutex m_mutex; // Guards everything but the cameras, which guard themselves.
    std::vector<std::string> m_calls;
    std::expected<NetworkSurvey, CameraError> m_findResult;
    std::chrono::milliseconds m_findTime{0};
    std::function<void(const std::stop_token& stopToken)> m_onFind;
    std::map<std::string, CFakeLiveCamera> m_cameras; // By serial number. The map does not change after the constructor.
};
