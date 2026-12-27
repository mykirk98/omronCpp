#include "InspectionItem.h"

#include <optional>

#include "InspectionResult.h"

std::optional<Mismatch> GetMismatch(const InspectionItem& item) noexcept
{
    // Without a reference nothing was looked for, so nothing was missed.
    if (!item.truth || !item.result || item.result->GetReason() == NotJudgedReason::NoReference)
    {
        return std::nullopt;
    }

    const Verdict verdict = item.result->GetVerdict();
    if (item.truth == Truth::Defect && (verdict == Verdict::Ok || verdict == Verdict::NotJudged))
    {
        return Mismatch::Missed;
    }

    if (item.truth == Truth::Good && verdict == Verdict::Ng)
    {
        return Mismatch::FalseAlarm;
    }

    return std::nullopt;
}

bool IsUnreadable(const InspectionItem& item) noexcept
{
    return item.result && item.result->GetVerdict() == Verdict::Unreadable;
}
