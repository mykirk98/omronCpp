#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <stop_token>
#include <string>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraRoster.h"
#include "CameraRow.h"
#include "CheckedCamera.h"
#include "FakeCameraNetwork.h"
#include "FakeCameraSettingsObserver.h"
#include "FakeFrameObserver.h"
#include "FakeLiveCamera.h"
#include "FakeLogger.h"
#include "FakeRosterObserver.h"

/**
 * @brief A `CCameraRoster` that has found the nine cameras of a `CFakeCameraNetwork` and connects to those that a test names, with everything that sees what happens. `SERIAL1` to `SERIAL5` are on port 1 and the others on port 2, and `SERIAL3`, `SERIAL4`, `SERIAL6` and `SERIAL7` are color cameras.
 */
class CConnectedRoster final
{
public:
    CConnectedRoster();

    /**
     * @brief Check a camera that is `Found` and do every task, after which it is connected and selected, matches its clock to those of others as in the program, and shoots `Continuous` with the frame rate that it had.
     * @param sSerialNumber Serial number of the camera.
     * @param now Time from which its images are expected.
     * @throws std::logic_error The camera is not connected after that, for example because the fake refuses to.
     */
    void Connect(const std::string& sSerialNumber, std::chrono::steady_clock::time_point now);

    /**
     * @brief Do every task that the roster has, as the program does in a thread of its own, but without telling a person when something does not work.
     * @param now Time of the tasks, so that lost cameras are connected again when they are due.
     */
    void Settle(std::chrono::steady_clock::time_point now);

    /**
     * @brief Connect to a camera behind the back of the roster, to give it to `CCameraRoster::Admit`.
     * @param sSerialNumber Serial number of the camera.
     * @return The camera, which matches its clock to those of others and shoots `Continuous`.
     * @throws std::bad_expected_access<CameraError> The fake refuses something.
     */
    [[nodiscard]] std::unique_ptr<CCheckedCamera> Open(const std::string& sSerialNumber);

    /**
     * @brief Get the roster.
     * @return The one roster of this object.
     */
    [[nodiscard]] CCameraRoster& GetRoster() noexcept;

    /**
     * @brief Get the network, which a search or a new connection of the code under test needs.
     * @return Network of the nine cameras.
     */
    [[nodiscard]] CFakeCameraNetwork& GetNetwork() noexcept;

    /**
     * @brief Get a camera to tell it what to do, such as sending an image, or to see what was done with it.
     * @param sSerialNumber Serial number of the camera.
     * @return The camera, whether it is connected or not.
     * @throws std::out_of_range There is no camera with that serial number.
     */
    [[nodiscard]] CFakeLiveCamera& GetCamera(const std::string& sSerialNumber);

    /**
     * @brief Look at a line of the list as the observer got it last.
     * @param sSerialNumber Serial number of the camera.
     * @return The line.
     * @throws std::out_of_range The list has no line of that camera.
     */
    [[nodiscard]] CameraRow GetRow(const std::string& sSerialNumber) const;

    /**
     * @brief Get what the list told so far.
     * @return Observer of the roster.
     */
    [[nodiscard]] const CFakeRosterObserver& GetRosterObserver() const noexcept;

    /**
     * @brief Get the settings that the cameras told so far.
     * @return Observer of every connected camera.
     */
    [[nodiscard]] const CFakeCameraSettingsObserver& GetSettingsObserver() const noexcept;

    /**
     * @brief Get the images that arrived so far.
     * @return Observer of every connected camera.
     */
    [[nodiscard]] const CFakeFrameObserver& GetFrameObserver() const noexcept;

    /**
     * @brief Get the two observers above for code under test that connects to cameras itself.
     * @return References to them.
     */
    [[nodiscard]] CameraObservers GetCameraObservers() noexcept;

    /**
     * @brief Get the log of the connected cameras, which the code under test can share.
     * @return Logger with the lines so far.
     */
    [[nodiscard]] CFakeLogger& GetLogger() noexcept;

private:
    [[nodiscard]] std::expected<std::unique_ptr<CCheckedCamera>, CameraError> TryOpen(const CameraDescriptor& camera, std::stop_token stopToken);

    void Do(CloseTask& task, std::chrono::steady_clock::time_point now);
    void Do(DropTask& task, std::chrono::steady_clock::time_point now);
    void Do(ConnectTask& task, std::chrono::steady_clock::time_point now);
    void Do(ReconnectTask& task, std::chrono::steady_clock::time_point now);

    // The roster comes last, because its cameras use all others until they are gone.
    CFakeCameraNetwork m_network;
    CFakeRosterObserver m_rosterObserver;
    CFakeCameraSettingsObserver m_settingsObserver;
    CFakeFrameObserver m_frameObserver;
    CFakeLogger m_logger;
    CCameraRoster m_roster{m_rosterObserver};
};
