#pragma once

#include <array>
#include <expected>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

#include "Comparison.h"
#include "LocalTime.h"
#include "PartGeometry.h"

/** @brief Width and height of every map of a reference, in cells. */
constexpr int MAP_SIZE = 350;

/**
 * @brief The values of a reference that are saved. Every map has `MAP_SIZE` rows and columns.
 */
struct ReferenceData
{
    std::string sName;                ///< Name that a person gave the reference, not empty
    LocalTime createdAt;              ///< When the reference was made
    int iImageCount = 0;              ///< Normal images it was made from, at least `CReference::MINIMUM_IMAGE_COUNT`
    int iImageWidth = 0;              ///< Width of the normal images, in pixels
    int iImageHeight = 0;             ///< Height of the normal images, in pixels
    int iLevel = 0;                   ///< Gray level from 0 to 255 that divides the part from the darker background
    double scale = 0.0;               ///< Size of the working picture as a multiple of the size of the image, above 0
    int iSymmetry = 0;                ///< Rotational symmetry, from 1 to `part::MAXIMUM_SYMMETRY`
    cv::Mat solid;                    ///< Filled shape (`CV_8UC1`), 255 where every normal image has the part
    cv::Mat open;                     ///< Shape without its holes (`CV_8UC1`), 255 where every normal image has the part
    cv::Mat mean;                     ///< Mean of the values to compare (`CV_32FC3`)
    cv::Mat spread;                   ///< Standard deviation of the values to compare (`CV_32FC3`), 0 or more
    std::array<double, 3> limits{};   ///< Greatest normal score of each of the `RuleMaps`, above 0
    std::vector<cv::Mat> otherShapes; ///< Lightness of each normal part of another shape (`CV_32FC1`)
};

/**
 * @brief What normal parts look like, and what images are judged by. It never changes, so several threads may use one object at once, as long as nobody writes to a map it gives out, not even through a copy.
 */
class CReference final
{
public:
    /** @brief Fewest normal images that a reference is made from. */
    static constexpr int MINIMUM_IMAGE_COUNT = 20;

    /**
     * @brief Make a reference from values that may be wrong, such as those read from a file.
     * @param data Values of the reference, whose maps are copied.
     * @return The reference, or the name of the first wrong value as the reference file spells it.
     */
    [[nodiscard]] static std::expected<CReference, std::string> Create(ReferenceData data);

    /**
     * @brief Read the values that are saved.
     * @return Values that the reference was made from.
     */
    [[nodiscard]] const ReferenceData& GetData() const noexcept;

    /**
     * @brief Read the shape that parts are lined up with.
     * @return Filled shape with its outline and its unwrapped shape.
     */
    [[nodiscard]] const part::CReferenceShape& GetShape() const noexcept;

    /**
     * @brief Read which cells are inside the part.
     * @return Map of the inside, as `comparison::FindInside` gives it.
     */
    [[nodiscard]] const cv::Mat& GetInside() const noexcept;

    /**
     * @brief Read the rules that compare an image with the normal ones.
     * @return Rules for the mean and the spread, with the range of the lightness of the mean.
     */
    [[nodiscard]] const CComparison& GetComparison() const noexcept;

    /**
     * @brief Read the rules that compare an image with the normal parts of another shape, whose colors count only inside that shape.
     * @return Rules for every position in which each other shape looks the same, in no particular order; empty without other shapes.
     */
    [[nodiscard]] const std::vector<CComparison>& GetOtherComparisons() const noexcept;

private:
    CReference(ReferenceData data, part::CReferenceShape shape, cv::Mat inside, CComparison comparison, std::vector<CComparison> otherComparisons) noexcept;

    ReferenceData m_data;
    part::CReferenceShape m_shape;
    cv::Mat m_inside;
    CComparison m_comparison;
    std::vector<CComparison> m_otherComparisons;
};
