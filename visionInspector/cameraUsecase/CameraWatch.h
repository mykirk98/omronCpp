#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>

struct CameraDescriptor;
class CCameraNoticeBoard;
class CCameraRoster;
class CCheckedCamera;
class ICameraWatchObserver;

/**
 * @brief Watches the images of the connected cameras, and tells a person when they stop, when many are missing or when a white balance takes too long. One thread at a time may use it.
 */
class CCameraWatch final
{
public:
    static constexpr std::chrono::seconds RATE_WINDOW{2};  ///< Time over which the images per second and the load of a port are averaged
    static constexpr std::chrono::seconds LOST_AFTER{5};   ///< Time without an image after which a camera is `Lost`
    static constexpr std::chrono::seconds LOSS_WINDOW{10}; ///< Time in which `MANY_LOST_IMAGES` have to be missing before a person is told
    static constexpr uint64_t MANY_LOST_IMAGES = 3;        ///< Number of images that shows that too much is sent, because now and then one gets lost anyway

    /**
     * @param roster Cameras to watch; must outlive this object.
     * @param notices Shows what a person has to know; must outlive this object.
     * @param observer Gets what was measured; must outlive this object.
     */
    CCameraWatch(CCameraRoster& roster, CCameraNoticeBoard& notices, ICameraWatchObserver& observer);

    /**
     * @brief Look once at every connected camera and tell the observer about those that are connected after that, because one without images becomes `Lost`, but do nothing while a set is being captured.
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

    /** @brief A look that found more lost images than the one before. */
    struct LossGrowth
    {
        std::chrono::steady_clock::time_point seenAt; ///< Time of the look
        uint64_t countBefore = 0;                     ///< Number of lost images before it
    };

    /** @brief What the looks found of the images that a camera lost. */
    struct LossHistory
    {
        std::chrono::steady_clock::time_point connectedAt; ///< Time that the roster told at the last look, which changes when the camera comes back from the inspection, has captured a set or is checked again
        uint64_t count = 0;                                ///< Number of lost images at the last look
        std::deque<LossGrowth> growths = {};               ///< Those within `LOSS_WINDOW` before the last one, oldest first
    };

    /** @brief Mark a camera as lost and tell a person. */
    void GiveUp(const CameraDescriptor& camera, std::chrono::steady_clock::time_point now);

    /** @brief Tell a person when the white balance of a camera took too long. */
    void CheckBalance(CCheckedCamera& camera, std::chrono::steady_clock::time_point now);

    /** @brief Count the images that did not arrive from a camera, and tell a person when there are more than at the last look and many within `LOSS_WINDOW`, or else only keep the number of a visible notice up to date. */
    [[nodiscard]] uint64_t CheckLostCount(CCheckedCamera& camera, std::chrono::steady_clock::time_point connectedAt, std::chrono::steady_clock::time_point now);

    /** @brief Tell the observer the brightness of the newest image of the selected camera, unless it has that already. */
    void MeasureSelected();

    CCameraRoster& m_roster;
    CCameraNoticeBoard& m_notices;
    ICameraWatchObserver& m_observer;
    std::map<std::string, LossHistory> m_losses; // By serial number. Kept while the inspection has the camera, which goes on counting.
    std::optional<MeasuredImage> m_measured;     // Nothing before the first look.
};
