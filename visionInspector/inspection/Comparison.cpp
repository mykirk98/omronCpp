#include "Comparison.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

static constexpr double VALUE_SIGMA = 3.0;
static constexpr double GAMMA = 2.2;
static constexpr double DARKEST_COLOR = 0.002; // Keeps the ratio of two nearly black colors from being arbitrary
static constexpr int INSIDE_LEVEL = 127;
static constexpr int INSIDE_DEPTH = 9;

static constexpr int LIGHTNESS_REACH = 5;
static constexpr double LIGHTNESS_LEAST_SPREAD = 1.5;
static constexpr double LIGHTNESS_SIGMA = 1.5;

static constexpr double RED_LEAST_SPREAD = 0.014;
static constexpr double RED_SIGMA = 4.0;
static constexpr double BLUE_LEAST_SPREAD = 0.022;
static constexpr double BLUE_SIGMA = 1.5;
static constexpr double GREATEST_INCREASE = -4.0; // Keeps a very green cell from hiding a scratch beside it
static constexpr double LEAST_WEIGHT = 0.15;

static cv::Mat Blur(const cv::Mat& map, double sigma)
{
    cv::Mat blurred;
    cv::GaussianBlur(map, blurred, cv::Size{}, sigma);
    return blurred;
}

static cv::Mat GetChannel(const cv::Mat& map, int iChannel)
{
    cv::Mat channel;
    cv::extractChannel(map, channel, iChannel);
    return channel;
}

static cv::Mat BlurAndHalve(const cv::Mat& picture)
{
    cv::Mat halved;
    cv::resize(Blur(picture, VALUE_SIGMA), halved, cv::Size{picture.cols / 2, picture.rows / 2}, 0.0, 0.0, cv::INTER_AREA);
    return halved;
}

static cv::Mat MeasureLightness(const cv::Mat& image)
{
    cv::Mat scaled;
    image.convertTo(scaled, CV_32F, 1.0 / 255.0);
    cv::Mat lab;
    cv::cvtColor(scaled, lab, cv::COLOR_BGR2Lab);
    return BlurAndHalve(GetChannel(lab, 0));
}

/** @brief Measure how much light of each color there is. */
static cv::Mat MeasureColors(const cv::Mat& image)
{
    cv::Mat table(1, 256, CV_32FC1);
    for (int i = 0; i < table.cols; ++i)
    {
        // An image stores the light raised to 1 / GAMMA.
        table.at<float>(0, i) = static_cast<float>(std::pow(i / 255.0, GAMMA));
    }

    cv::Mat colors;
    cv::LUT(image, table, colors);
    return BlurAndHalve(colors) + cv::Scalar::all(DARKEST_COLOR);
}

static cv::Mat GetLogRatio(const cv::Mat& numerator, const cv::Mat& denominator)
{
    cv::Mat ratio = numerator / denominator;
    cv::log(ratio, ratio);
    return ratio;
}

/** @brief Tell whether these are values and an inside that cover the same cells. */
static bool FitTogether(const cv::Mat& values, const cv::Mat& inside)
{
    return values.type() == CV_32FC3 && inside.type() == CV_8UC1 && values.size() == inside.size();
}

static double GetMedian(const cv::Mat& map, const cv::Mat& mask)
{
    std::vector<float> cells;
    for (int y = 0; y < map.rows; ++y)
    {
        for (int x = 0; x < map.cols; ++x)
        {
            if (mask.at<uchar>(y, x) != 0)
            {
                cells.push_back(map.at<float>(y, x));
            }
        }
    }
    if (cells.empty())
    {
        return 0.0;
    }

    const auto middle = cells.begin() + static_cast<std::ptrdiff_t>(cells.size() / 2);
    std::ranges::nth_element(cells, middle);
    const double upper = *middle;
    if (cells.size() % 2 == 1)
    {
        return upper;
    }
    return (*std::max_element(cells.begin(), middle) + upper) / 2.0;
}

cv::Mat comparison::MeasureValues(const cv::Mat& uprightImage)
{
    cv::Mat image = uprightImage;
    if (uprightImage.channels() == 1)
    {
        cv::cvtColor(uprightImage, image, cv::COLOR_GRAY2BGR);
    }

    const cv::Mat colors = MeasureColors(image);
    const cv::Mat green = GetChannel(colors, 1);
    const std::vector<cv::Mat> channels{MeasureLightness(image), GetLogRatio(green, GetChannel(colors, 2)), GetLogRatio(green, GetChannel(colors, 0))};
    cv::Mat values;
    cv::merge(channels, values);
    return values;
}

cv::Mat comparison::FindInside(const cv::Mat& open)
{
    const cv::Mat shape = open > INSIDE_LEVEL;
    cv::Mat inside;
    cv::erode(shape, inside, cv::Mat{}, cv::Point{-1, -1}, INSIDE_DEPTH);
    return inside;
}

cv::Mat comparison::SubtractMedianRatios(const cv::Mat& values, const cv::Mat& inside)
{
    if (!FitTogether(values, inside))
    {
        throw std::invalid_argument{"the values and the inside do not fit together"};
    }

    const cv::Scalar medians{0.0, GetMedian(GetChannel(values, 1), inside), GetMedian(GetChannel(values, 2), inside)};
    return values - medians;
}

LightnessRange comparison::FindLightnessRange(const cv::Mat& lightness)
{
    const cv::Mat reach = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size{LIGHTNESS_REACH, LIGHTNESS_REACH});
    LightnessRange range;
    cv::erode(lightness, range.lowest, reach);
    cv::dilate(lightness, range.highest, reach);
    return range;
}

double comparison::GetScore(const cv::Mat& map)
{
    double score = 0.0;
    cv::minMaxLoc(map, nullptr, &score);
    return score;
}

CComparison::CComparison(LightnessRange lightnessRange, cv::Mat lightnessTolerance, cv::Mat inside, std::array<ColorRule, 2> colorRules)
    : m_lightnessRange{std::move(lightnessRange)},
      m_lightnessTolerance{std::move(lightnessTolerance)},
      m_inside{std::move(inside)},
      m_colorRules{std::move(colorRules)}
{
}

CComparison CComparison::Create(const cv::Mat& mean, const cv::Mat& spread, const cv::Mat& inside)
{
    if (mean.empty() || !FitTogether(mean, inside) || !FitTogether(spread, inside))
    {
        throw std::invalid_argument{"the mean, the spread and the inside do not fit together"};
    }

    cv::Mat insideWeight; // 1 inside, 0 elsewhere
    inside.convertTo(insideWeight, CV_32F, 1.0 / 255.0);
    const auto makeColorRule = [&](int iChannel, double leastSpread, double sigma) {
        return ColorRule{iChannel, sigma, GetChannel(mean, iChannel), GetChannel(spread, iChannel) + leastSpread, insideWeight / (Blur(insideWeight, sigma) + LEAST_WEIGHT)};
    };

    return CComparison{
        comparison::FindLightnessRange(GetChannel(mean, 0)),
        GetChannel(spread, 0) + LIGHTNESS_LEAST_SPREAD,
        insideWeight,
        {makeColorRule(1, RED_LEAST_SPREAD, RED_SIGMA), makeColorRule(2, BLUE_LEAST_SPREAD, BLUE_SIGMA)}};
}

const LightnessRange& CComparison::GetLightnessRange() const noexcept
{
    return m_lightnessRange;
}

RuleMaps CComparison::Compare(const cv::Mat& values) const
{
    return {CompareLightness(values, m_lightnessRange), CompareColor(values, m_colorRules[0]), CompareColor(values, m_colorRules[1])};
}

cv::Mat CComparison::CompareLightness(const cv::Mat& values, const LightnessRange& range) const
{
    const cv::Mat lightness = GetChannel(values, 0);
    const cv::Mat above = lightness - range.highest;
    const cv::Mat below = range.lowest - lightness;
    const cv::Mat beyond = cv::max(cv::max(above, below), 0.0);
    return Blur(beyond / m_lightnessTolerance, LIGHTNESS_SIGMA);
}

cv::Mat CComparison::CompareColor(const cv::Mat& values, const ColorRule& rule) const
{
    const cv::Mat reduction = cv::max((rule.mean - GetChannel(values, rule.iChannel)) / rule.tolerance, GREATEST_INCREASE);
    return Blur(reduction.mul(m_inside), rule.sigma).mul(rule.weight);
}
