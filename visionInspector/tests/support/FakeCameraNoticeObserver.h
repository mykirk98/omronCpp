#pragma once

#include <mutex>
#include <optional>
#include <vector>

#include "CameraNotice.h"
#include "ICameraNoticeObserver.h"

/**
 * @brief Observer that collects the notices of the camera workspace in memory. One thread may read them while another changes the notice.
 */
class CFakeCameraNoticeObserver final : public ICameraNoticeObserver
{
public:
    /**
     * @brief Tell which changes the code under test reported so far.
     * @return What every call got, in the order of the calls: a notice, or nothing for one that is gone.
     */
    [[nodiscard]] std::vector<std::optional<CameraNotice>> GetCalls() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_calls;
    }

    /**
     * @brief Tell which notice a person sees now.
     * @return What the last call got, or nothing before the first call.
     */
    [[nodiscard]] std::optional<CameraNotice> GetVisible() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_calls.empty() ? std::nullopt : m_calls.back();
    }

    void OnNoticeChanged(const std::optional<CameraNotice>& notice) override
    {
        const std::scoped_lock lock{m_mutex};
        m_calls.push_back(notice);
    }

private:
    mutable std::mutex m_mutex;
    std::vector<std::optional<CameraNotice>> m_calls;
};
