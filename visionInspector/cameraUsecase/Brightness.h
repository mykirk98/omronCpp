#pragma once

#include <array>
#include <cstddef>
#include <string>

#include <opencv2/core.hpp>

/**
 * @brief How the brightness of the pixels of an image is distributed.
 */
struct Brightness
{
    static constexpr size_t BIN_COUNT = 64; ///< Number of equally wide bins that the values from 0 to 255 are divided into

    std::array<double, BIN_COUNT> shares{}; ///< Share of the pixels in each bin from dark to bright, which add up to 1
    double clippedShare = 0.0;              ///< Share of the pixels that are as bright as a pixel can be, from 0 to 1
};

/**
 * @brief The brightness of an image together with the camera that it came from.
 */
struct CameraBrightness
{
    std::string sSerialNumber; ///< Serial number of the camera
    Brightness brightness;     ///< Brightness of the image
};

/**
 * @brief Measure the brightness of an image, where the brightest of the three colors of a pixel counts.
 * @param image Image of 8 bits with 1 channel or 3 channels and at least one pixel, which several threads may measure at once.
 * @return Distribution of the brightness over all pixels.
 */
[[nodiscard]] Brightness MeasureBrightness(const cv::Mat& image);
