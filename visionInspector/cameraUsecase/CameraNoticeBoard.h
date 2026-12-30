#pragma once

#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "CameraNotice.h"

class ICameraNoticeObserver;
class ILogger;

/**
 * @brief Holds the one notice that the camera workspace shows. Several threads may use one object at once.
 */
class CCameraNoticeBoard final
{
public:
    /**
     * @param observer Gets the notice each time it changes.
     * @param logger Gets the problems that nobody logged yet.
     */
    CCameraNoticeBoard(ICameraNoticeObserver& observer, ILogger& logger);

    /**
     * @brief Show a notice in place of the last one and log it, except that an `ImagesNotReceived` never replaces a notice: it changes the number in the one of its camera, or is logged once while another notice hides it.
     * @param notice Notice to show.
     * @param cause Why it happened, in more detail than the notice tells.
     */
    void Show(const CameraNotice& notice, std::string_view cause);

    /**
     * @brief Show a notice in place of the last one when its problem is in the log already.
     * @param notice Notice to show.
     */
    void ShowLogged(const CameraNotice& notice);

    /**
     * @brief Change the number in a visible `ImagesNotReceived` of a camera without logging it, and do nothing while another notice or none is visible.
     * @param notice Notice with the camera and the new number.
     */
    void UpdateImagesNotReceived(const ImagesNotReceived& notice);

    /** @brief Remove the notice because a person pressed its button. */
    void Dismiss();

    /** @brief Remove a visible `CameraNotFound` because there are cameras now. */
    void ResolveCameraNotFound();

    /**
     * @brief Remove a visible `CameraLost` of a camera because it is connected again or no longer checked.
     * @param sSerialNumber Serial number of the camera.
     */
    void ResolveCameraLost(const std::string& sSerialNumber);

    /**
     * @brief Remove a visible `ImagesNotReceived` of a camera because its images are counted from zero again.
     * @param sSerialNumber Serial number of the camera.
     */
    void ResolveImagesNotReceived(const std::string& sSerialNumber);

private:
    void Replace(const std::optional<CameraNotice>& notice);
    void Update(const std::optional<CameraNotice>& notice);

    ICameraNoticeObserver& m_observer;
    ILogger& m_logger;
    std::mutex m_mutex;
    std::optional<CameraNotice> m_notice;
    std::set<std::string> m_loggedHiddenCameras; ///< Serial numbers of the cameras whose `ImagesNotReceived` the visible notice hides
};
