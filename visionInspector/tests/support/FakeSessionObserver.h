#pragma once

#include <cstddef>
#include <mutex>
#include <variant>
#include <vector>

#include "ISessionObserver.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "Summary.h"

/**
 * @brief What one call of `CFakeSessionObserver::OnListReplaced` got.
 */
struct ListReplacedCall
{
    std::vector<InspectionItem> items; ///< Every line of the list
    Summary summary;                   ///< Summary of the list
};

/**
 * @brief What one call of `CFakeSessionObserver::OnItemAppended` got.
 */
struct ItemAppendedCall
{
    InspectionItem item; ///< The new line
    Summary summary;     ///< Summary of the list
};

/**
 * @brief What one call of `CFakeSessionObserver::OnItemJudged` got.
 */
struct ItemJudgedCall
{
    size_t index = 0;         ///< Position of the image in the list
    CInspectionResult result; ///< The new result
    Summary summary;          ///< Summary of the list
};

/**
 * @brief What one call of `CFakeSessionObserver` got, whichever function was called.
 */
using SessionCall = std::variant<ListReplacedCall, ItemAppendedCall, ItemJudgedCall>;

/**
 * @brief Observer that collects the changes of a list in memory. One thread may read them while another changes the list.
 */
class CFakeSessionObserver final : public ISessionObserver
{
public:
    /**
     * @brief Tell which changes the code under test reported so far.
     * @return What every call got, in the order of the calls.
     */
    [[nodiscard]] std::vector<SessionCall> GetCalls() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_calls;
    }

    void OnListReplaced(const std::vector<InspectionItem>& items, const Summary& summary) override
    {
        const std::scoped_lock lock{m_mutex};
        m_calls.emplace_back(ListReplacedCall{.items = items, .summary = summary});
    }

    void OnItemAppended(const InspectionItem& item, const Summary& summary) override
    {
        const std::scoped_lock lock{m_mutex};
        m_calls.emplace_back(ItemAppendedCall{.item = item, .summary = summary});
    }

    void OnItemJudged(size_t index, const CInspectionResult& result, const Summary& summary) override
    {
        const std::scoped_lock lock{m_mutex};
        m_calls.emplace_back(ItemJudgedCall{.index = index, .result = result, .summary = summary});
    }

private:
    mutable std::mutex m_mutex;
    std::vector<SessionCall> m_calls;
};
