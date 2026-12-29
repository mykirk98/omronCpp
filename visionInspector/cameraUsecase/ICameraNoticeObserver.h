#pragma once

#include <optional>

#include "CameraNotice.h"

/**
 * @brief Gets the notice of the camera workspace each time it changes, one call after the other in the order of the changes. Several threads may call it, so it copies what it needs, returns at once and calls nothing of the camera workspace.
 */
class ICameraNoticeObserver
{
public:
    virtual ~ICameraNoticeObserver() = default;

    ICameraNoticeObserver(const ICameraNoticeObserver&) = delete;
    ICameraNoticeObserver& operator=(const ICameraNoticeObserver&) = delete;
    ICameraNoticeObserver(ICameraNoticeObserver&&) = delete;
    ICameraNoticeObserver& operator=(ICameraNoticeObserver&&) = delete;

    /**
     * @brief Take the notice that a person sees from now on.
     * @param notice The new notice, or nothing when the last one is gone.
     */
    virtual void OnNoticeChanged(const std::optional<CameraNotice>& notice) = 0;

protected:
    ICameraNoticeObserver() = default;
};
