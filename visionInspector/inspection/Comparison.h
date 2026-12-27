#pragma once

#include <array>

#include <opencv2/core.hpp>

/**
 * @brief The lightness that is normal at each cell, wide enough for an outline that is two cells away.
 */
struct LightnessRange
{
    cv::Mat lowest;  ///< Least normal lightness (`CV_32FC1`)
    cv::Mat highest; ///< Greatest normal lightness (`CV_32FC1`)
};

/**
 * @brief How much an image differs at each cell (`CV_32FC1`), by rule: shape and lightness, less green for the red, less green for the blue.
 */
using RuleMaps = std::array<cv::Mat, 3>;

/**
 * @brief The values an image is compared by, in three channels: the lightness from 0 to 100, ln(green / red) and ln(green / blue).
 */
namespace comparison
{
/**
 * @brief Measure the values to compare, on a map half the size of the image.
 * @param uprightImage Image of 8 bits with 1 channel or 3 channels in the order blue, green, red, with the part upright in the middle.
 * @return Map of the values (`CV_32FC3`), with the tint of the whole image still in the ratios.
 */
[[nodiscard]] cv::Mat MeasureValues(const cv::Mat& uprightImage);

/**
 * @brief Find the cells far enough inside the part that its outline and its holes do not affect them.
 * @param open Shape of the part without its holes (`CV_8UC1`), 255 where every normal image has the part.
 * @return Map of the inside (`CV_8UC1`), 255 inside and 0 elsewhere.
 */
[[nodiscard]] cv::Mat FindInside(const cv::Mat& open);

/**
 * @brief Remove the tint of the whole image from both ratios.
 * @param values Map of the values from `MeasureValues`.
 * @param inside Map of the inside from `FindInside`.
 * @return Copy of the values whose ratios have a median of 0 over the inside, or the same values when nothing is inside.
 * @throws std::invalid_argument The maps differ in size, or have another format.
 */
[[nodiscard]] cv::Mat SubtractMedianRatios(const cv::Mat& values, const cv::Mat& inside);

/**
 * @brief Find the lightness that is normal at each cell when a part with this lightness is normal.
 * @param lightness Map of the lightness (`CV_32FC1`), the first channel of the values.
 * @return Range of the lightness, on maps of the same size.
 */
[[nodiscard]] LightnessRange FindLightnessRange(const cv::Mat& lightness);

/**
 * @brief Read the score of one rule, which is the greatest difference on its map.
 * @param map One of the `RuleMaps`.
 * @return Score of the rule, greater when the image differs more.
 */
[[nodiscard]] double GetScore(const cv::Mat& map);
} // namespace comparison

/**
 * @brief The rules that tell how much an image differs from the normal ones. Several threads may use one object at once.
 */
class CComparison final
{
public:
    /**
     * @brief Prepare the rules once for the many images that are compared with the same normal ones.
     * @param mean Mean of the values of the normal images (`CV_32FC3`), taken after `comparison::SubtractMedianRatios`.
     * @param spread Standard deviation of the same values (`CV_32FC3`), 0 or more.
     * @param inside Map of the inside from `comparison::FindInside`.
     * @return Rules for images whose maps have the size of `mean`.
     * @throws std::invalid_argument A map is empty, or its size or format does not fit the others.
     */
    [[nodiscard]] static CComparison Create(const cv::Mat& mean, const cv::Mat& spread, const cv::Mat& inside);

    /**
     * @brief Read the range that `Compare` holds the lightness against.
     * @return Range of the lightness of the mean.
     */
    [[nodiscard]] const LightnessRange& GetLightnessRange() const noexcept;

    /**
     * @brief Tell how much an image differs by every rule.
     * @param values Values of the image, taken after `comparison::SubtractMedianRatios`.
     * @return Map of each rule.
     */
    [[nodiscard]] RuleMaps Compare(const cv::Mat& values) const;

    /**
     * @brief Tell how much an image differs in shape and lightness from a normal part of another shape.
     * @param values Values of the image, as for `Compare`.
     * @param range Range of the lightness of the other shape, from `comparison::FindLightnessRange`.
     * @return Map that can replace the first of the `RuleMaps`.
     */
    [[nodiscard]] cv::Mat CompareLightness(const cv::Mat& values, const LightnessRange& range) const;

private:
    struct ColorRule
    {
        int iChannel = 0;   ///< Channel of the values that holds the ratio
        double sigma = 0.0; ///< How far the rule averages, in cells
        cv::Mat mean;       ///< Mean of the ratio
        cv::Mat tolerance;  ///< Difference that counts as 1
        cv::Mat weight;     ///< Turns the blurred differences into their average inside, and into 0 elsewhere
    };

    CComparison(LightnessRange lightnessRange, cv::Mat lightnessTolerance, cv::Mat inside, std::array<ColorRule, 2> colorRules);

    [[nodiscard]] cv::Mat CompareColor(const cv::Mat& values, const ColorRule& rule) const;

    LightnessRange m_lightnessRange;
    cv::Mat m_lightnessTolerance;
    cv::Mat m_inside;
    std::array<ColorRule, 2> m_colorRules;
};
