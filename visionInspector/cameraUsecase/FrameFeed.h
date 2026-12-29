#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>

#include <opencv2/core.hpp>

struct CameraFrame;

/**
 * @brief The images that one camera sends one after the other, of which it keeps only the newest. Several threads may use one object at once.
 */
class CFrameFeed final
{
public:
    static constexpr std::chrono::seconds COUNTED_TIME{10}; ///< Time before the newest image within which `CountSince` knows every image

    /**
     * @brief The newest image of the camera.
     */
    struct Latest
    {
        cv::Mat image;       ///< The image, whose pixels nobody changes any more, or an empty matrix before the first one
        uint64_t number = 0; ///< Place of the image in the order of arrival, from 1, which no other image has
    };

    /**
     * @brief Take an image that just arrived.
     * @param frame Image that the computer received after all those before.
     */
    void Accept(const CameraFrame& frame);

    /**
     * @brief Get the newest image without copying its pixels.
     * @return The image and its number, which tells whether it is the same one as last time.
     */
    [[nodiscard]] Latest GetLatest() const;

    /**
     * @brief Count the images that arrived after a time, also those that nobody got from `GetLatest`.
     * @param since Time after which they arrived; images that arrived `COUNTED_TIME` or longer before the newest one are left out, however early this is.
     * @return Number of those images.
     */
    [[nodiscard]] size_t CountSince(std::chrono::steady_clock::time_point since) const;

    /**
     * @brief Tell when the newest image arrived.
     * @return Time that the computer received it, or nothing before the first one.
     */
    [[nodiscard]] std::optional<std::chrono::steady_clock::time_point> GetLastArrival() const;

private:
    mutable std::mutex m_mutex; // Guards everything below.
    Latest m_latest;
    std::deque<std::chrono::steady_clock::time_point> m_arrivals; // Earliest first; the last one belongs to m_latest.
};
