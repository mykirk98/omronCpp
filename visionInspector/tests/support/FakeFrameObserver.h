#pragma once

#include <cstddef>
#include <map>
#include <mutex>
#include <string>

#include <opencv2/core.hpp>

#include "IFrameObserver.h"

/**
 * @brief Observer that counts the images of each camera and keeps only the newest, as the window does, so that a test can measure memory. Several threads may use it at once.
 */
class CFakeFrameObserver final : public IFrameObserver
{
public:
    /**
     * @brief Tell how many images of a camera the code under test reported so far.
     * @param sSerialNumber Serial number of the camera.
     * @return Number of images, 0 for a camera without any.
     */
    [[nodiscard]] size_t GetCount(const std::string& sSerialNumber) const
    {
        const std::scoped_lock lock{m_mutex};
        const auto found = m_frames.find(sSerialNumber);
        return found == m_frames.end() ? 0 : found->second.count;
    }

    /**
     * @brief Get the newest image of a camera.
     * @param sSerialNumber Serial number of the camera.
     * @return The image with the pixels that the code under test gave, not a copy, or an empty matrix when there is none.
     */
    [[nodiscard]] cv::Mat GetLatest(const std::string& sSerialNumber) const
    {
        const std::scoped_lock lock{m_mutex};
        const auto found = m_frames.find(sSerialNumber);
        return found == m_frames.end() ? cv::Mat{} : found->second.latest;
    }

    void OnFrame(const std::string& sSerialNumber, const cv::Mat& image) override
    {
        const std::scoped_lock lock{m_mutex};
        Frames& frames = m_frames[sSerialNumber];
        ++frames.count;
        frames.latest = image;
    }

private:
    /** @brief The images of one camera. */
    struct Frames
    {
        size_t count = 0; ///< Number of images so far
        cv::Mat latest;   ///< The newest one
    };

    mutable std::mutex m_mutex;
    std::map<std::string, Frames> m_frames;
};
