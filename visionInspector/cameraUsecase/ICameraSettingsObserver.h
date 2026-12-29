#pragma once

#include <string>

struct CameraSettings;

/**
 * @brief Gets the settings of a camera each time they were read. Several threads may call it, so it copies what it needs, returns at once and calls nothing of the camera workspace.
 */
class ICameraSettingsObserver
{
public:
    virtual ~ICameraSettingsObserver() = default;

    ICameraSettingsObserver(const ICameraSettingsObserver&) = delete;
    ICameraSettingsObserver& operator=(const ICameraSettingsObserver&) = delete;
    ICameraSettingsObserver(ICameraSettingsObserver&&) = delete;
    ICameraSettingsObserver& operator=(ICameraSettingsObserver&&) = delete;

    /**
     * @brief Take the values that a camera uses, also when it starts or ends to adjust its white balance.
     * @param sSerialNumber Serial number of the camera.
     * @param settings Values that the camera uses now.
     * @param bBalancing Whether the camera is adjusting its white balance.
     */
    virtual void OnSettingsChanged(const std::string& sSerialNumber, const CameraSettings& settings, bool bBalancing) = 0;

protected:
    ICameraSettingsObserver() = default;
};
