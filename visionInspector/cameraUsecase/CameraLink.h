#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <stop_token>
#include <string>

#include "CameraDescriptor.h"
#include "CameraError.h"
#include "CameraNotice.h"
#include "CameraRoster.h"
#include "CheckedCamera.h"
#include "ILiveCamera.h"

class CCameraNoticeBoard;
class ICameraNetwork;
class ILogger;

/**
 * @brief Connects to the cameras that a person checks, also again after a loss, and disconnects them with the values that they had before. One thread at a time may call `SettleNext` and `CloseAll`, while others call the rest.
 */
class CCameraLink final
{
public:
    static constexpr std::chrono::seconds CONNECT_TIMEOUT{30}; ///< Longest time to connect to a camera that was just checked
    static constexpr std::chrono::seconds RETRY_TIMEOUT{5};    ///< Longest time of one try to connect to a lost camera again

    /**
     * @param roster Knows what to do next and holds the connected cameras; must outlive this object, as all others here.
     * @param notices Gets the problems that a person has to know.
     * @param network Connects to the cameras; must also outlive the connected ones.
     * @param observers Get the values and the images of the cameras; must also outlive the connected ones.
     * @param logger Gets a line each time that a camera was connected or disconnected; must also outlive the connected ones.
     */
    CCameraLink(CCameraRoster& roster, CCameraNoticeBoard& notices, ICameraNetwork& network, const CameraObservers& observers, ILogger& logger);

    /**
     * @brief Check a camera that is `Found`, so that `SettleNext` connects to it.
     * @param sSerialNumber Serial number of the camera; one that is not `Found` stays as it is.
     */
    void Check(const std::string& sSerialNumber);

    /**
     * @brief Remove the check of a camera, so that `SettleNext` disconnects it, and its notices about a loss and about images that were not received.
     * @param sSerialNumber Serial number of the camera; one that is not checked or that is `Inspecting` stays as it is.
     */
    void Uncheck(const std::string& sSerialNumber);

    /**
     * @brief Do the next task of the roster and only that one: disconnect a camera, end a dead connection, connect to a camera or try once to connect to a lost one again.
     * @param now Time at which this function begins, not that at which somebody asked for it, because the time that it takes to connect is added to tell when a camera was connected.
     * @param stopToken A stop ends a try to connect without a notice, as the end of the check does, and leaves all further tasks to `CloseAll`.
     * @return `true` when it did a task, so that there may be more. Every connection that the task had to end is gone then, also after an exception.
     */
    [[nodiscard]] bool SettleNext(std::chrono::steady_clock::time_point now, std::stop_token stopToken);

    /** @brief Give all cameras back what the program changed and disconnect them before the program ends, each in a thread of its own, and wait for the last one. */
    void CloseAll();

private:
    /** @brief Why there is no connection to a camera that was just checked. */
    struct ConnectFailure
    {
        CameraNotice notice; ///< What a person gets to know, unless the try was stopped
        std::string sCause;  ///< Cause for the log
    };

    /** @brief Do a `ConnectTask`, whose camera is not `Connecting` any more after that, whatever happens. */
    void Connect(const ConnectTask& task, std::chrono::steady_clock::duration clockOffset, const std::stop_token& stopToken);

    /** @brief Connect to a camera and let it send images as every camera does at first, or leave it as it was. */
    [[nodiscard]] std::expected<std::unique_ptr<CCheckedCamera>, ConnectFailure> TryToConnect(const ConnectTask& task, const std::stop_token& stopToken);

    /** @brief Do a `ReconnectTask`. */
    void Reconnect(const ReconnectTask& task, std::chrono::steady_clock::duration clockOffset, const std::stop_token& stopToken);

    /** @brief Connect to a camera until the time is over, its check is removed or the program ends. */
    [[nodiscard]] std::expected<std::unique_ptr<ILiveCamera>, CameraError> Open(const CameraDescriptor& camera, std::chrono::seconds timeout, const std::stop_token& unchecked, const std::stop_token& stopToken);

    /** @brief Give a camera its values back, or log that this did not work. */
    void Restore(CCheckedCamera& camera);

    /** @brief Give a camera its values back and disconnect it before this function returns. */
    void Close(std::unique_ptr<CCheckedCamera> pCamera);

    CCameraRoster& m_roster;
    CCameraNoticeBoard& m_notices;
    ICameraNetwork& m_network;
    const CameraObservers m_observers;
    ILogger& m_logger;
};
