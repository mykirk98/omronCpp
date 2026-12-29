#pragma once

#include <mutex>
#include <string>
#include <vector>

#include "CameraSettings.h"
#include "ICameraSettingsObserver.h"

/**
 * @brief What one call of `CFakeCameraSettingsObserver::OnSettingsChanged` got.
 */
struct SettingsChangedCall
{
    std::string sSerialNumber; ///< Serial number of the camera
    CameraSettings settings;   ///< Values that the camera uses
    bool bBalancing = false;   ///< The camera is adjusting its white balance
};

/**
 * @brief Observer that collects the settings of the cameras in memory. One thread may read them while another changes a camera.
 */
class CFakeCameraSettingsObserver final : public ICameraSettingsObserver
{
public:
    /**
     * @brief Tell which settings the code under test reported so far.
     * @return What every call got, in the order of the calls.
     */
    [[nodiscard]] std::vector<SettingsChangedCall> GetCalls() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_calls;
    }

    void OnSettingsChanged(const std::string& sSerialNumber, const CameraSettings& settings, bool bBalancing) override
    {
        const std::scoped_lock lock{m_mutex};
        m_calls.push_back({.sSerialNumber = sSerialNumber, .settings = settings, .bBalancing = bBalancing});
    }

private:
    mutable std::mutex m_mutex;
    std::vector<SettingsChangedCall> m_calls;
};
