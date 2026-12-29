#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>

struct CameraDescriptor;
class CCameraNoticeBoard;
class CCameraRoster;
class CCheckedCamera;
class ICameraWatchObserver;

/**
 * @brief Watches the images of the connected cameras, and tells a person when they stop, when some are missing or when a white balance takes too long. One thread at a time may use it.
 */
class CCameraWatch final
{
public:
    static constexpr std::chrono::seconds RATE_WINDOW{2}; ///< Time over which the images per second and the load of a port are averaged
    static constexpr std::chrono::seconds LOST_AFTER{5};  ///< Time without an image after which a camera is `Lost`

    /**
     * @param roster Cameras to watch; must outlive this object.
     * @param notices Shows what a person has to know; must outlive this object.
     * @param observer Gets what was measured; must outlive this object.
     */
    CCameraWatch(CCameraRoster& roster, CCameraNoticeBoard& notices, ICameraWatchObserver& observer);

    /**
     * @brief Look once at every connected camera and tell the observer about those that are connected after that, because one without images becomes `Lost`.
     * @param now Time of this look, which may be over already when the thread was busy: images that arrived later do not count for the averages.
     */
    void Tick(std::chrono::steady_clock::time_point now);

private:
    /** @brief The image whose brightness the observer got, or none when the number is 0. */
    struct MeasuredImage
    {
        std::string sSerialNumber; ///< Serial number of its camera
        uint64_t number = 0;       ///< Its `CFrameFeed::Latest::number`

        bool operator==(const MeasuredImage&) const = default;
    };

    /** @brief Mark a camera as lost and tell a person. */
    void GiveUp(const CameraDescriptor& camera, std::chrono::steady_clock::time_point now);

    /** @brief Tell a person when the white balance of a camera took too long. */
    void CheckBalance(CCheckedCamera& camera, std::chrono::steady_clock::time_point now);

    /** @brief Count the images that did not arrive from a camera, and tell a person when there are more than at the last look. */
    [[nodiscard]] uint64_t CheckLostCount(CCheckedCamera& camera);

    /** @brief Tell the observer the brightness of the newest image of the selected camera, unless it has that already. */
    void MeasureSelected();

    CCameraRoster& m_roster;
    CCameraNoticeBoard& m_notices;
    ICameraWatchObserver& m_observer;
    std::map<std::string, uint64_t> m_lostCounts; // By serial number, as of the last look. Kept while the inspection has the camera, which goes on counting.
    std::optional<MeasuredImage> m_measured;      // Nothing before the first look.
};
