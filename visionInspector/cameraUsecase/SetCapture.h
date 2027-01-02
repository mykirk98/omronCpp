#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <span>

#include "CameraRoster.h"

class CCameraNoticeBoard;
class CCheckedCamera;
class ICameraNetwork;
class ICaptureStore;
class IClock;
class ILogger;
class ISetListObserver;
class ISetRecordWriter;

/**
 * @brief What capturing sets uses outside the program, where the same object also serves others at the same time.
 */
struct SetCapturePorts
{
    ICameraNetwork& network;   ///< Sends the signals
    ICaptureStore& store;      ///< Keeps the images
    ISetRecordWriter& records; ///< Keeps a record of each set next to its images
    const IClock& clock;       ///< Tells the time of each set
    ILogger& logger;           ///< Gets a line for each signal, each image that arrived and each saved set
};

/**
 * @brief Captures sets of images that all connected cameras take together, and saves those of the same checked cameras in one folder. One thread at a time may call `Run`, while others call `Request`.
 */
class CSetCapture final
{
public:
    static constexpr std::chrono::seconds IMAGE_TIMEOUT{5};         ///< Longest time from the first signal until the last image
    static constexpr uint64_t MINIMUM_FREE_BYTES = 100'000'000'000; ///< Least space on the disk for another set

    /**
     * @param roster Holds the cameras; must outlive this object, as all others here.
     * @param notices Gets the problems that a person has to know.
     * @param observer Gets every change of the list of sets.
     * @param ports What capturing a set uses outside the program.
     */
    CSetCapture(CCameraRoster& roster, CCameraNoticeBoard& notices, ISetListObserver& observer, const SetCapturePorts& ports);

    /**
     * @brief Decide on the cameras and the number of a new set, tell the observer the number and leave the rest to `Run`.
     * @return `false` when no set can be captured now, because no camera is `Connected`, a checked one is `Connecting` or the last set is not over.
     */
    [[nodiscard]] bool Request();

    /**
     * @brief Capture and save the set of the last `Request`, unless that was done already, and then let its cameras send images again and tell the observer that the capture is over, also after an exception.
     * @param now Time at which this function begins, not that of the request, because the time that it takes is added to tell from when the cameras have to send images again.
     */
    void Run(std::chrono::steady_clock::time_point now);

private:
    /** @brief A set that nobody has captured yet. */
    struct RequestedSet
    {
        SetParty party;               ///< Its cameras
        size_t number = 0;            ///< Its number in the folder, from 1
        std::filesystem::path folder; ///< Full path of the folder of the last set, or empty when this one needs a new folder
    };

    /** @brief The folder that the sets go into until the checked cameras change. */
    struct SetFolder
    {
        std::filesystem::path path; ///< Full path
        uint64_t checkRevision = 0; ///< `SetParty::checkRevision` of the set that it was created for
        size_t nextNumber = 1;      ///< Number of the next set, which is that of the last one again when that saved no image
    };

    /** @brief Get the requested set, which nobody else gets after that, or nothing when there is none. */
    [[nodiscard]] std::optional<RequestedSet> TakeRequested();

    /** @brief Capture and save a set with its cameras, which are used by nobody else, and add it to the list. */
    void Capture(const RequestedSet& requested, std::span<CCheckedCamera* const> cameras);

    /** @brief Get the folder for a set, which is a new one with an empty list when it needs that, or tell a person that there is none. */
    [[nodiscard]] std::optional<std::filesystem::path> PrepareFolder(const RequestedSet& requested);

    /** @brief Give the cameras back to everybody, and tell the observer after that, so that what it starts finds them free. */
    void End(std::chrono::steady_clock::time_point now);

    CCameraRoster& m_roster;
    CCameraNoticeBoard& m_notices;
    ISetListObserver& m_observer;
    const SetCapturePorts m_ports;

    // Guards everything below. Held from the begin of a set in the roster until the observer knows its number, and from
    // the end of a set until the observer knows that, because otherwise the end of a set could reach the observer after
    // the number of the next one. Not held while a set is captured, when a request has to be refused without waiting.
    std::mutex m_mutex;
    std::optional<RequestedSet> m_requested;
    std::optional<SetFolder> m_folder;
};
