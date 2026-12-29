#pragma once

#include <chrono>
#include <cstdint>

#include <opencv2/core.hpp>

/**
 * @brief Image that a camera sent. Nothing changes its pixels after it was handed out.
 */
struct GrabbedFrame
{
    cv::Mat image;                                    ///< Pixels of 8 bits with 1 channel, or with 3 channels in the order blue, green, red
    int64_t timestampNs = 0;                          ///< Time in nanoseconds that the camera wrote into the image when the exposure ended
    std::chrono::steady_clock::time_point receivedAt; ///< When this computer received it
};
