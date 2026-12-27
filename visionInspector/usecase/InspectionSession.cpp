#include "InspectionSession.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "ISessionObserver.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "Summary.h"
#include "VerdictBasis.h"

CInspectionSession::CInspectionSession(ISessionObserver& observer)
    : m_observer{observer}
{
}

void CInspectionSession::Replace(std::vector<InspectionItem> items)
{
    m_items = std::move(items);
    m_basis.reset();
    m_counter = CSummaryCounter{};
    for (const InspectionItem& item : m_items)
    {
        m_counter.Add(item);
    }

    m_observer.OnListReplaced(m_items, GetSummary());
}

size_t CInspectionSession::BeginRun(const VerdictBasis& basis)
{
    const Summary summary = GetSummary();
    const bool bAllInspected = summary.inspectedCount == summary.imageCount;
    const bool bStartOver = summary.inspectedCount > 0 && (bAllInspected || m_basis != basis);
    m_basis = basis;
    if (bStartOver)
    {
        for (InspectionItem& item : m_items)
        {
            ChangeResult(item, std::nullopt);
        }

        m_observer.OnListReplaced(m_items, GetSummary());
    }

    const auto next = std::ranges::find_if(m_items, [](const InspectionItem& item) { return !item.result; });
    return static_cast<size_t>(std::ranges::distance(m_items.begin(), next));
}

void CInspectionSession::SetResult(size_t index, CInspectionResult result)
{
    InspectionItem& item = m_items.at(index);
    ChangeResult(item, std::move(result));
    m_observer.OnItemJudged(index, *item.result, GetSummary());
}

void CInspectionSession::Append(InspectionItem item)
{
    m_items.push_back(std::move(item));
    m_counter.Add(m_items.back());
    m_observer.OnItemAppended(m_items.back(), GetSummary());
}

void CInspectionSession::ReplaceResults(std::vector<CInspectionResult> results, const VerdictBasis& basis)
{
    if (results.size() != GetSummary().inspectedCount)
    {
        throw std::invalid_argument{"Every inspected image needs exactly one new result"};
    }

    auto newResult = results.begin();
    for (InspectionItem& item : m_items)
    {
        if (item.result)
        {
            ChangeResult(item, std::move(*newResult));
            ++newResult;
        }
    }

    m_basis = basis;
    m_observer.OnListReplaced(m_items, GetSummary());
}

const std::vector<InspectionItem>& CInspectionSession::GetItems() const noexcept
{
    return m_items;
}

const std::optional<VerdictBasis>& CInspectionSession::GetBasis() const noexcept
{
    return m_basis;
}

Summary CInspectionSession::GetSummary() const
{
    return m_counter.GetSummary();
}

void CInspectionSession::ChangeResult(InspectionItem& item, std::optional<CInspectionResult> result)
{
    m_counter.Remove(item);
    item.result = std::move(result);
    m_counter.Add(item);
}
