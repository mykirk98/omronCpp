#include "Judge.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include "Comparison.h"
#include "InspectionResult.h"
#include "PartGeometry.h"
#include "Reference.h"
#include "Sensitivity.h"

// The values are those of docs/inspection/inspection-method.md, section 5.
static constexpr double USUAL_TOLERANCE = 0.97;
static constexpr int USUAL_LEVEL = 5;
static constexpr double TOLERANCE_STEP = 0.95;
// Side of a cell of a map, in pixels of the upright picture.
static constexpr double CELL_SIDE = static_cast<double>(part::UPRIGHT_SIZE) / MAP_SIZE;

namespace
{
/** @brief A part as it is compared with the normal ones. */
struct MeasuredPart
{
    cv::Mat values;    ///< Values to compare, without the tint of the image
    cv::Mat stretched; ///< Cells (`CV_8UC1`) that are 255 where a pixel is not from the image but repeats the edge of a picture
};
} // namespace

/** @brief Find how much an image may differ, as a multiple of the limits of the reference. */
static double FindTolerance(CSensitivity sensitivity)
{
    return USUAL_TOLERANCE * std::pow(TOLERANCE_STEP, sensitivity.GetLevel() - USUAL_LEVEL);
}

/** @brief Find the cells that show more than the image does, as `MeasuredPart::stretched` holds them. */
static cv::Mat FindStretchedCells(const part::Alignment& alignment, cv::Size imageSize)
{
    const part::WorkingPicture& picture = alignment.picture;
    const cv::Point2d start = picture.scale * cv::Point2d{-picture.origin};
    const cv::Point2d end = picture.scale * cv::Point2d{cv::Point{imageSize} - picture.origin};
    // The pixels of the working picture that lie in the image as a whole.
    const cv::Rect inImage{cv::Point{cvCeil(start.x), cvCeil(start.y)}, cv::Point{cvFloor(end.x), cvFloor(end.y)}};
    cv::Mat mask = cv::Mat::zeros(picture.pixels.size(), CV_8UC1);
    mask(inImage & cv::Rect{cv::Point{}, mask.size()}).setTo(255);
    return part::MakeUprightMap(mask, alignment.pose) < 255;
}

/** @brief Measure a part that was lined up with the reference. */
static MeasuredPart MeasurePart(const part::Alignment& alignment, const CReference& reference, cv::Size imageSize)
{
    const cv::Mat upright = part::MakeUpright(alignment.picture.pixels, alignment.pose);
    return {.values = comparison::SubtractMedianRatios(comparison::MeasureValues(upright), reference.GetInside()),
            .stretched = FindStretchedCells(alignment, imageSize)};
}

/** @brief Tell how much a part differs from the normal ones of one shape at each cell, as a multiple of the limits. */
static RuleMaps CompareWithShape(const MeasuredPart& part, const CComparison& shape, const std::array<double, 3>& limits)
{
    RuleMaps maps = shape.Compare(part.values);
    for (size_t rule = 0; rule < maps.size(); ++rule)
    {
        maps.at(rule) /= limits.at(rule);
        // Here and not among the regions, so that the scores and the regions always follow from the same cells.
        maps.at(rule).setTo(0.0, part.stretched);
    }
    return maps;
}

/**
 * @brief Compare a part with the normal shape that it belongs to.
 * @param part Part to compare.
 * @param reference What is normal, with every normal shape.
 * @param tolerance How much a part may differ, as a multiple of the limits.
 * @return Maps that stay within the tolerance for one of the shapes, or else the maps that show the defects.
 */
static RuleMaps CompareWithReference(const MeasuredPart& part, const CReference& reference, double tolerance)
{
    const std::array<double, 3>& limits = reference.GetData().limits;
    const auto isWithin = [tolerance](const cv::Mat& map) { return comparison::GetScore(map) <= tolerance; };
    const RuleMaps usual = CompareWithShape(part, reference.GetComparison(), limits);
    if (std::ranges::all_of(usual, isWithin))
    {
        return usual;
    }
    std::optional<RuleMaps> sameShape = isWithin(usual[0]) ? std::optional{usual} : std::nullopt;
    for (const CComparison& shape : reference.GetOtherComparisons())
    {
        const RuleMaps maps = CompareWithShape(part, shape, limits);
        if (std::ranges::all_of(maps, isWithin))
        {
            return maps;
        }
        if (!sameShape.has_value() && isWithin(maps[0]))
        {
            sameShape = maps;
        }
    }
    // The closest shape would mark sound edges of a bent part as well, so a part without a normal shape is shown by the usual one.
    return sameShape.value_or(usual);
}

/**
 * @brief Follow the outer edges of the cells of a blob.
 * @param blob Map of one blob (`CV_8UC1`), 255 on it and 0 elsewhere.
 * @return Corners of the outline, counted in cells from the upper left corner of the map.
 */
static std::vector<cv::Point> TraceOutline(const cv::Mat& blob)
{
    // On a grid of the corners of the cells, mark those that touch a cell of the blob.
    cv::Mat corners;
    cv::copyMakeBorder(blob, corners, 0, 1, 0, 1, cv::BORDER_CONSTANT, cv::Scalar{0});
    cv::dilate(corners, corners, cv::Mat::ones(2, 2, CV_8UC1), cv::Point{1, 1});
    std::vector<std::vector<cv::Point>> outlines;
    cv::findContours(corners, outlines, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
    return outlines.front();
}

/** @brief Make a defect region of every blob in a map (`CV_8UC1`) that is 255 where the part differs too much. */
static std::vector<DefectRegion> FindRegions(const cv::Mat& defects, const part::Alignment& alignment)
{
    cv::Mat labels;
    cv::Mat stats;
    cv::Mat centroids;
    const int iCount = cv::connectedComponentsWithStats(defects, labels, stats, centroids, 8, CV_32S);
    const double cellArea = std::pow(CELL_SIDE / alignment.picture.scale, 2);
    std::vector<DefectRegion> regions;
    for (int iLabel = 1; iLabel < iCount; ++iLabel)
    {
        const cv::Rect box{stats.at<int>(iLabel, cv::CC_STAT_LEFT), stats.at<int>(iLabel, cv::CC_STAT_TOP),
                           stats.at<int>(iLabel, cv::CC_STAT_WIDTH), stats.at<int>(iLabel, cv::CC_STAT_HEIGHT)};
        DefectRegion region{.iArea = cvRound(stats.at<int>(iLabel, cv::CC_STAT_AREA) * cellArea)};
        for (const cv::Point& corner : TraceOutline(labels(box) == iLabel))
        {
            // A position is the middle of a pixel, so the edge of the picture is half a pixel before the first one.
            const cv::Point2d position = CELL_SIDE * cv::Point2d{box.tl() + corner} - cv::Point2d{0.5, 0.5};
            region.outline.emplace_back(part::FindImagePosition(alignment, position));
        }
        regions.push_back(std::move(region));
    }
    return regions;
}

CInspectionResult inspection::Judge(const std::optional<cv::Mat>& image, const CReference* pReference, CSensitivity sensitivity)
{
    if (!image.has_value())
    {
        return CInspectionResult::Unreadable();
    }
    const cv::Size imageSize = image->size();
    if (pReference == nullptr)
    {
        return CInspectionResult::NotJudged(NotJudgedReason::NoReference, imageSize);
    }
    const ReferenceData& data = pReference->GetData();
    if (imageSize != cv::Size{data.iImageWidth, data.iImageHeight})
    {
        return CInspectionResult::NotJudged(NotJudgedReason::SizeDiffers, imageSize);
    }
    const std::optional<part::Alignment> alignment = part::Align(*image, data.iLevel, data.scale, pReference->GetShape());
    if (!alignment.has_value())
    {
        return CInspectionResult::NotJudged(NotJudgedReason::PartNotFound, imageSize);
    }

    const double tolerance = FindTolerance(sensitivity);
    const RuleMaps maps = CompareWithReference(MeasurePart(*alignment, *pReference, imageSize), *pReference, tolerance);
    const cv::Mat differences = cv::max(cv::max(maps[0], maps[1]), maps[2]);
    std::vector<DefectRegion> regions = FindRegions(differences > tolerance, *alignment);
    return regions.empty() ? CInspectionResult::Ok(imageSize) : CInspectionResult::Ng(imageSize, std::move(regions));
}
