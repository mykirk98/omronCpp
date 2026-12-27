#include "InspectionResult.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include <opencv2/core/types.hpp>

CInspectionResult::CInspectionResult(Verdict verdict, std::optional<NotJudgedReason> reason, cv::Size imageSize, std::vector<DefectRegion> regions) noexcept
    : m_verdict{verdict},
      m_reason{reason},
      m_imageSize{imageSize},
      m_regions{std::move(regions)}
{
}

CInspectionResult CInspectionResult::Ok(cv::Size imageSize)
{
    return CInspectionResult{Verdict::Ok, std::nullopt, imageSize, {}};
}

CInspectionResult CInspectionResult::Ng(cv::Size imageSize, std::vector<DefectRegion> regions)
{
    if (regions.empty())
    {
        throw std::invalid_argument{"An NG result needs at least one defect region"};
    }

    // Stable, so regions of the same area are numbered the same way on every platform.
    std::ranges::stable_sort(regions, std::ranges::greater{}, &DefectRegion::iArea);

    return CInspectionResult{Verdict::Ng, std::nullopt, imageSize, std::move(regions)};
}

CInspectionResult CInspectionResult::NotJudged(NotJudgedReason reason, cv::Size imageSize)
{
    return CInspectionResult{Verdict::NotJudged, reason, imageSize, {}};
}

CInspectionResult CInspectionResult::Unreadable()
{
    return CInspectionResult{Verdict::Unreadable, std::nullopt, cv::Size{}, {}};
}

Verdict CInspectionResult::GetVerdict() const noexcept
{
    return m_verdict;
}

std::optional<NotJudgedReason> CInspectionResult::GetReason() const noexcept
{
    return m_reason;
}

const std::vector<DefectRegion>& CInspectionResult::GetRegions() const noexcept
{
    return m_regions;
}

cv::Size CInspectionResult::GetImageSize() const noexcept
{
    return m_imageSize;
}
