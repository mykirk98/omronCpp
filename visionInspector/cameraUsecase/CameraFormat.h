#pragma once

#include <cstddef>
#include <string>

/**
 * @brief Kind of the pixels that a camera sends.
 */
enum class PixelKind
{
    Mono8,  ///< Grey values of 8 bits
    Bayer8, ///< Bayer pattern of 8 bits, which makes a color image
    Other   ///< Anything else, which the program cannot show
};

/**
 * @brief Size and pixels of the images that a camera sends.
 */
struct CameraFormat
{
    int iWidth = 0;                    ///< Width of an image in pixels
    int iHeight = 0;                   ///< Height of an image in pixels
    PixelKind kind = PixelKind::Other; ///< Kind of the pixels
    std::string sPixelFormat;          ///< Name of the pixel format as the camera tells it
    size_t bytesPerFrame = 0;          ///< Bytes that the camera sends for one image

    bool operator==(const CameraFormat&) const = default;
};
