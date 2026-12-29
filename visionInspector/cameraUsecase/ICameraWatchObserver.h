#pragma once

#include <optional>
#include <vector>

struct CameraBrightness;
struct CameraStats;
struct PortLoad;

/**
 * @brief Gets what the program measures while it watches the images of the cameras. Several threads may call it, so it copies what it needs, returns at once and calls nothing of the camera workspace.
 */
class ICameraWatchObserver
{
public:
    virtual ~ICameraWatchObserver() = default;

    ICameraWatchObserver(const ICameraWatchObserver&) = delete;
    ICameraWatchObserver& operator=(const ICameraWatchObserver&) = delete;
    ICameraWatchObserver(ICameraWatchObserver&&) = delete;
    ICameraWatchObserver& operator=(ICameraWatchObserver&&) = delete;

    /**
     * @brief Take how well the images arrive, each time the program looked, also when nothing changed.
     * @param cameras Every connected camera.
     * @param ports Every port with a connected camera.
     */
    virtual void OnStats(const std::vector<CameraStats>& cameras, const std::vector<PortLoad>& ports) = 0;

    /**
     * @brief Take the brightness of the newest image of the selected camera, only when it changed.
     * @param brightness The new distribution with its camera, or nothing when the selected camera is not connected or sent no image yet.
     */
    virtual void OnBrightness(const std::optional<CameraBrightness>& brightness) = 0;

protected:
    ICameraWatchObserver() = default;
};
