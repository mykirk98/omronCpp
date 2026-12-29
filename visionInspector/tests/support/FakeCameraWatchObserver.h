#pragma once

#include <mutex>
#include <optional>
#include <vector>

#include "Brightness.h"
#include "CameraRow.h"
#include "ICameraWatchObserver.h"

/**
 * @brief What one call of `CFakeCameraWatchObserver::OnStats` got.
 */
struct StatsCall
{
    std::vector<CameraStats> cameras; ///< Every connected camera
    std::vector<PortLoad> ports;      ///< Every port with a connected camera
};

/**
 * @brief Observer that collects in memory what was measured while the images of the cameras were watched. One thread may read it while another watches.
 */
class CFakeCameraWatchObserver final : public ICameraWatchObserver
{
public:
    /**
     * @brief Tell how well the images arrived so far.
     * @return What every call got, in the order of the calls.
     */
    [[nodiscard]] std::vector<StatsCall> GetStatsCalls() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_statsCalls;
    }

    /**
     * @brief Tell which brightness the code under test reported so far.
     * @return What every call got, in the order of the calls: a distribution with its camera, or nothing.
     */
    [[nodiscard]] std::vector<std::optional<CameraBrightness>> GetBrightnessCalls() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_brightnessCalls;
    }

    void OnStats(const std::vector<CameraStats>& cameras, const std::vector<PortLoad>& ports) override
    {
        const std::scoped_lock lock{m_mutex};
        m_statsCalls.push_back({.cameras = cameras, .ports = ports});
    }

    void OnBrightness(const std::optional<CameraBrightness>& brightness) override
    {
        const std::scoped_lock lock{m_mutex};
        m_brightnessCalls.push_back(brightness);
    }

private:
    mutable std::mutex m_mutex;
    std::vector<StatsCall> m_statsCalls;
    std::vector<std::optional<CameraBrightness>> m_brightnessCalls;
};
