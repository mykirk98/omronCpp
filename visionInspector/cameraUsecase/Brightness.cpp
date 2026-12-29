#include "Brightness.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>

#include <opencv2/core.hpp>

static constexpr size_t LEVEL_COUNT = 256;
static constexpr size_t LEVELS_PER_BIN = LEVEL_COUNT / Brightness::BIN_COUNT;

using LevelCounts = std::array<size_t, LEVEL_COUNT>;

static uchar GetLevel(uchar grey) noexcept
{
    return grey;
}

static uchar GetLevel(const cv::Vec3b& color) noexcept
{
    return std::max({color[0], color[1], color[2]});
}

/** @brief Count the pixels of each brightness from 0 to 255. */
template <typename Pixel>
static LevelCounts CountLevels(const cv::Mat& image)
{
    LevelCounts counts{};
    for (int iRow = 0; iRow < image.rows; ++iRow)
    {
        for (const Pixel& pixel : std::span{image.ptr<Pixel>(iRow), static_cast<size_t>(image.cols)})
        {
            ++counts[GetLevel(pixel)];
        }
    }
    return counts;
}

Brightness MeasureBrightness(const cv::Mat& image)
{
    const LevelCounts counts = image.channels() == 1 ? CountLevels<uchar>(image) : CountLevels<cv::Vec3b>(image);

    const auto pixelCount = static_cast<double>(image.total());
    Brightness brightness{.clippedShare = static_cast<double>(counts.back()) / pixelCount};
    for (size_t level = 0; level < LEVEL_COUNT; ++level)
    {
        brightness.shares[level / LEVELS_PER_BIN] += static_cast<double>(counts[level]) / pixelCount;
    }
    return brightness;
}
