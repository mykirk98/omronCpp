#pragma once

#include <string>

#include <opencv2/core.hpp>

/**
 * @brief Gets every image of the cameras that shoot continuously. The threads of the cameras call it, so it returns at once and calls nothing of the camera workspace.
 */
class IFrameObserver
{
public:
    virtual ~IFrameObserver() = default;

    IFrameObserver(const IFrameObserver&) = delete;
    IFrameObserver& operator=(const IFrameObserver&) = delete;
    IFrameObserver(IFrameObserver&&) = delete;
    IFrameObserver& operator=(IFrameObserver&&) = delete;

    /**
     * @brief Take an image that just arrived.
     * @param sSerialNumber Serial number of the camera.
     * @param image Image of 8 bits with 1 channel or 3 channels in the order blue, green, red, whose pixels nobody changes any more.
     */
    virtual void OnFrame(const std::string& sSerialNumber, const cv::Mat& image) = 0;

protected:
    IFrameObserver() = default;
};
