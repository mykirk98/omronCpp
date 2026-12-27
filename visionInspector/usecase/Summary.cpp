#include "Summary.h"

#include <cstddef>
#include <optional>
#include <span>
#include <stdexcept>

#include "InspectionItem.h"
#include "InspectionResult.h"

Summary Summarize(std::span<const InspectionItem> items)
{
    CSummaryCounter counter;
    for (const InspectionItem& item : items)
    {
        counter.Add(item);
    }

    return counter.GetSummary();
}

void CSummaryCounter::Add(const InspectionItem& item)
{
    ++m_lineCounts[GetKind(item)];
}

void CSummaryCounter::Remove(const InspectionItem& item)
{
    const auto found = m_lineCounts.find(GetKind(item));
    if (found == m_lineCounts.end())
    {
        throw std::invalid_argument{"The line to remove was never counted"};
    }

    --found->second;
    if (found->second == 0)
    {
        m_lineCounts.erase(found);
    }
}

Summary CSummaryCounter::GetSummary() const
{
    const size_t withoutReferenceCount = CountLines([](const LineKind& kind) { return kind.reason == NotJudgedReason::NoReference; });
    const bool bRates = withoutReferenceCount == 0;

    return Summary{
        .imageCount = CountLines([](const LineKind&) { return true; }),
        .inspectedCount = CountLines([](const LineKind& kind) { return kind.verdict.has_value(); }),
        .okCount = CountVerdict(Verdict::Ok),
        .ngCount = CountVerdict(Verdict::Ng),
        .notJudgedCount = CountVerdict(Verdict::NotJudged),
        .withoutReferenceCount = withoutReferenceCount,
        .unreadableCount = CountVerdict(Verdict::Unreadable),
        .caught = bRates ? GetNgRate(Truth::Defect) : std::nullopt,
        .falseAlarm = bRates ? GetNgRate(Truth::Good) : std::nullopt};
}

CSummaryCounter::LineKind CSummaryCounter::GetKind(const InspectionItem& item) noexcept
{
    if (!item.result)
    {
        return LineKind{.truth = item.truth, .verdict = std::nullopt, .reason = std::nullopt};
    }

    return LineKind{.truth = item.truth, .verdict = item.result->GetVerdict(), .reason = item.result->GetReason()};
}

template <typename Condition>
size_t CSummaryCounter::CountLines(Condition condition) const
{
    size_t sum = 0;
    for (const auto& [kind, lineCount] : m_lineCounts)
    {
        if (condition(kind))
        {
            sum += lineCount;
        }
    }

    return sum;
}

size_t CSummaryCounter::CountVerdict(Verdict verdict) const
{
    return CountLines([verdict](const LineKind& kind) { return kind.verdict == verdict; });
}

std::optional<Rate> CSummaryCounter::GetNgRate(Truth truth) const
{
    const size_t total = CountLines([truth](const LineKind& kind) { return kind.truth == truth && kind.verdict && kind.verdict != Verdict::Unreadable; });
    if (total == 0)
    {
        return std::nullopt;
    }

    return Rate{.count = CountLines([truth](const LineKind& kind) { return kind.truth == truth && kind.verdict == Verdict::Ng; }), .total = total};
}
