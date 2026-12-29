#pragma once

#include <chrono>
#include <cstdint>
#include <functional>

#include <opencv2/core.hpp>

/**
 * @brief An image that a camera sent.
 */
struct CameraFrame
{
    cv::Mat image;                                    ///< Image of 8 bits with 1 channel or 3 channels in the order blue, green, red, whose pixels nobody changes any more
    int64_t cameraTimeNs = 0;                         ///< Time that the camera wrote into the image when the exposure ended, in ns of its own clock
    std::chrono::steady_clock::time_point receivedAt; ///< Time that the computer received the image
};

/**
 * @brief A function that gets each image as it arrives.
 */
using FrameHandler = std::function<void(const CameraFrame& frame)>;
