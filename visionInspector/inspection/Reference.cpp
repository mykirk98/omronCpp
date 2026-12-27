#include "Reference.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <expected>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>

#include "Comparison.h"
#include "LocalTime.h"
#include "PartGeometry.h"

// The ranges are those of docs/inspection/data-model.md, section 3.
static constexpr int BRIGHTEST_LEVEL = 255;
static constexpr int HIGHEST_SYMMETRY = 12;
// The file writes a time as `2026-12-27T12:40:05+09:00`, with four digits for the year and less than a day for the offset.
static constexpr int LAST_YEAR = 9999;
static constexpr int LARGEST_UTC_OFFSET = 24 * 60 - 1;
static constexpr float ANY_NUMBER = std::numeric_limits<float>::lowest();

static_assert(2 * MAP_SIZE == part::UPRIGHT_SIZE, "a map is half the size of the upright picture");

namespace
{
struct Check
{
    std::string sName;   ///< Name of the value in the reference file
    bool bValid = false; ///< The value is in its range
};
} // namespace

static bool IsWithin(int iValue, int iLowest, int iHighest) noexcept
{
    return iValue >= iLowest && iValue <= iHighest;
}

static bool IsFiniteAboveZero(double value) noexcept
{
    return std::isfinite(value) && value > 0.0;
}

static bool IsRealTime(const LocalTime& time) noexcept
{
    // The calendar keeps the month and the day in a byte each, so numbers beyond that must not reach it.
    if (!IsWithin(time.iYear, 1, LAST_YEAR) || !IsWithin(time.iMonth, 1, 12) || !IsWithin(time.iDay, 1, 31))
    {
        return false;
    }
    const std::chrono::year_month_day date{std::chrono::year{time.iYear}, std::chrono::month{static_cast<unsigned int>(time.iMonth)}, std::chrono::day{static_cast<unsigned int>(time.iDay)}};
    return date.ok() && IsWithin(time.iHour, 0, 23) && IsWithin(time.iMinute, 0, 59) && IsWithin(time.iSecond, 0, 59) &&
           IsWithin(time.iUtcOffsetMinutes, -LARGEST_UTC_OFFSET, LARGEST_UTC_OFFSET);
}

static bool IsMap(const cv::Mat& map, int iType)
{
    // A matrix of more than two dimensions has -1 rows and columns.
    return map.rows == MAP_SIZE && map.cols == MAP_SIZE && map.type() == iType;
}

/** @brief Tell whether this is a map of finite numbers from `lowest` on. */
static bool IsMapOfNumbers(const cv::Mat& map, int iType, float lowest)
{
    if (!IsMap(map, iType))
    {
        return false;
    }
    const cv::Mat numbers = map.reshape(1);
    return std::all_of(numbers.begin<float>(), numbers.end<float>(), [lowest](float number) { return std::isfinite(number) && number >= lowest; });
}

/** @brief Find the first value that is out of its range, in the order of the reference file. */
static std::optional<std::string> FindWrongValue(const ReferenceData& data)
{
    const std::array checks{
        Check{"name", !data.sName.empty()},
        Check{"created_at", IsRealTime(data.createdAt)},
        Check{"image_count", data.iImageCount >= CReference::MINIMUM_IMAGE_COUNT},
        Check{"image_width", data.iImageWidth >= 1},
        Check{"image_height", data.iImageHeight >= 1},
        Check{"level", IsWithin(data.iLevel, 0, BRIGHTEST_LEVEL)},
        Check{"scale", IsFiniteAboveZero(data.scale)},
        Check{"symmetry", IsWithin(data.iSymmetry, 1, HIGHEST_SYMMETRY)},
        Check{"solid", IsMap(data.solid, CV_8UC1)},
        Check{"open", IsMap(data.open, CV_8UC1)},
        Check{"mean", IsMapOfNumbers(data.mean, CV_32FC3, ANY_NUMBER)},
        Check{"spread", IsMapOfNumbers(data.spread, CV_32FC3, 0.0F)},
        Check{"limits", std::ranges::all_of(data.limits, IsFiniteAboveZero)},
        Check{"other_shapes", std::ranges::all_of(data.otherShapes, [](const cv::Mat& shape) { return IsMapOfNumbers(shape, CV_32FC1, ANY_NUMBER); })}};
    const auto wrong = std::ranges::find(checks, false, &Check::bValid);
    return wrong == checks.end() ? std::nullopt : std::optional{wrong->sName};
}

/** @brief Give the values maps of their own, which nobody else can write to. */
static void DetachMaps(ReferenceData& data)
{
    for (cv::Mat* pMap : {&data.solid, &data.open, &data.mean, &data.spread})
    {
        *pMap = pMap->clone();
    }
    for (cv::Mat& shape : data.otherShapes)
    {
        shape = shape.clone();
    }
}

/** @brief Make the rules for every other shape, in every position in which it looks the same. */
static std::vector<CComparison> MakeOtherComparisons(const ReferenceData& data, const CComparison& usual)
{
    std::vector<CComparison> comparisons;
    for (const cv::Mat& shape : data.otherShapes)
    {
        for (const cv::Mat& turned : part::RotateBySymmetry(shape, data.iSymmetry))
        {
            cv::Mat mean = data.mean.clone();
            cv::insertChannel(turned, mean, 0);
            // Where the shape differs, the part may be missing, and the colors of the background tell nothing about the part.
            cv::Mat open = data.open.clone();
            open.setTo(0, usual.CompareLightness(mean, usual.GetLightnessRange()) > data.limits[0]);
            comparisons.push_back(CComparison::Create(mean, data.spread, comparison::FindInside(open)));
        }
    }
    return comparisons;
}

CReference::CReference(ReferenceData data, part::CReferenceShape shape, cv::Mat inside, CComparison comparison, std::vector<CComparison> otherComparisons) noexcept
    : m_data{std::move(data)},
      m_shape{std::move(shape)},
      m_inside{std::move(inside)},
      m_comparison{std::move(comparison)},
      m_otherComparisons{std::move(otherComparisons)}
{
}

std::expected<CReference, std::string> CReference::Create(ReferenceData data)
{
    if (std::optional<std::string> wrongValue = FindWrongValue(data); wrongValue.has_value())
    {
        return std::unexpected{std::move(*wrongValue)};
    }

    DetachMaps(data);
    part::CReferenceShape shape = part::CReferenceShape::Create(data.solid);
    cv::Mat inside = comparison::FindInside(data.open);
    CComparison comparison = CComparison::Create(data.mean, data.spread, inside);
    std::vector<CComparison> otherComparisons = MakeOtherComparisons(data, comparison);
    return CReference{std::move(data), std::move(shape), std::move(inside), std::move(comparison), std::move(otherComparisons)};
}

const ReferenceData& CReference::GetData() const noexcept
{
    return m_data;
}

const part::CReferenceShape& CReference::GetShape() const noexcept
{
    return m_shape;
}

const cv::Mat& CReference::GetInside() const noexcept
{
    return m_inside;
}

const CComparison& CReference::GetComparison() const noexcept
{
    return m_comparison;
}

const std::vector<CComparison>& CReference::GetOtherComparisons() const noexcept
{
    return m_otherComparisons;
}
