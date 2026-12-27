#pragma once

#include <opencv2/core.hpp>

/**
 * @brief Tell whether two images or maps have the same size, the same type and the same values.
 * @param left One of them.
 * @param right The other one.
 */
[[nodiscard]] bool AreSame(const cv::Mat& left, const cv::Mat& right);

/**
 * @brief Take one of the values that every cell of a map has.
 * @param map Map with several channels.
 * @param iChannel Position of the value, from 0.
 * @return Map of that value alone.
 */
[[nodiscard]] cv::Mat GetChannel(const cv::Mat& map, int iChannel);
