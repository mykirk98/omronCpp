#pragma once

#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "CameraRow.h"
#include "IRosterObserver.h"

/**
 * @brief What one call of `CFakeRosterObserver::OnRosterChanged` got.
 */
struct RosterChangedCall
{
    std::vector<CameraRow> rows;                     ///< Every line of the list
    std::optional<std::string> selectedSerialNumber; ///< Serial number of the selected camera
};

/**
 * @brief Observer that collects the changes of the list of cameras in memory. One thread may read them while another changes the list.
 */
class CFakeRosterObserver final : public IRosterObserver
{
public:
    /**
     * @brief Tell which changes the code under test reported so far.
     * @return What every call got, in the order of the calls.
     */
    [[nodiscard]] std::vector<RosterChangedCall> GetCalls() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_calls;
    }

    void OnRosterChanged(const std::vector<CameraRow>& rows, const std::optional<std::string>& selectedSerialNumber) override
    {
        const std::scoped_lock lock{m_mutex};
        m_calls.push_back({.rows = rows, .selectedSerialNumber = selectedSerialNumber});
    }

private:
    mutable std::mutex m_mutex;
    std::vector<RosterChangedCall> m_calls;
};
