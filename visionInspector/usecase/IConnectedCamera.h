#pragma once

#include <chrono>
#include <expected>

#include <opencv2/core.hpp>

#include "CameraError.h"

/**
 * @brief A camera that is connected and captures an image when it is asked to. Destroying the object gives it back to the camera workspace, connected as before, or disconnects it when it did not come from there.
 */
class IConnectedCamera
{
public:
    virtual ~IConnectedCamera() = default;

    IConnectedCamera(const IConnectedCamera&) = delete;
    IConnectedCamera& operator=(const IConnectedCamera&) = delete;
    IConnectedCamera(IConnectedCamera&&) = delete;
    IConnectedCamera& operator=(IConnectedCamera&&) = delete;

    /**
     * @brief Ask for one image and drop every image that came before.
     * @return Nothing, or why the camera could not be asked.
     */
    [[nodiscard]] virtual std::expected<void, CameraError> RequestImage() = 0;

    /**
     * @brief Wait for the image that was asked for.
     * @param timeout Longest time to wait, after which the error is `TimedOut`.
     * @return Image of 8 bits with 1 channel or 3 channels in the order blue, green, red, or why there is none.
     */
    [[nodiscard]] virtual std::expected<cv::Mat, CameraError> WaitForImage(std::chrono::milliseconds timeout) = 0;

protected:
    IConnectedCamera() = default;
};
