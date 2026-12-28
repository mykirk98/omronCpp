#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <stop_token>
#include <string>

#include <opencv2/core.hpp>
#include <spdlog/fwd.h>

#include "CameraFailure.h"

/**
 * @brief Connection to one camera, which captures an image when it is asked to. Destroying the object stops the capture and disconnects the camera.
 */
class CCameraConnection final
{
public:
    ~CCameraConnection();

    CCameraConnection(const CCameraConnection&) = delete;
    CCameraConnection& operator=(const CCameraConnection&) = delete;
    CCameraConnection(CCameraConnection&&) = delete;
    CCameraConnection& operator=(CCameraConnection&&) = delete;

    /**
     * @brief Connect to one camera, make it wait for software triggers and start receiving, without changing any other camera.
     * @param sSerialNumber Serial number of the camera, which gets its address from `CAMERA_MAP` if this computer can reach it there
     * @param timeout Time to find the camera and to connect to it, after which no further attempt begins and the failure is `TimedOut`
     * @param stopToken Makes the failure `Stopped`, once the attempt that is under way has ended
     * @param pLogger Logger for the progress of the connection and for failures that no caller learns of, never null
     * @return The connection, never null, or the failure, which is not logged
     */
    [[nodiscard]] static std::expected<std::unique_ptr<CCameraConnection>, CameraFailure> Open(const std::string& sSerialNumber, std::chrono::milliseconds timeout, std::stop_token stopToken, std::shared_ptr<spdlog::logger> pLogger);

    /**
     * @brief Ask the camera for one image and drop every image that came before.
     * @return Nothing, or the failure, which is not logged
     */
    [[nodiscard]] std::expected<void, CameraFailure> Trigger();

    /**
     * @brief Wait for the image that the camera was asked for.
     * @param timeout Time after which the failure is `TimedOut`
     * @return Image of 8 bits with 1 channel or with 3 channels in the order blue, green, red, or the failure, which is not logged
     */
    [[nodiscard]] std::expected<cv::Mat, CameraFailure> WaitForImage(std::chrono::milliseconds timeout);

private:
    class CSession;

    /**
     * @param pSession Session with the connected camera, never null
     */
    explicit CCameraConnection(std::unique_ptr<CSession> pSession) noexcept;

    std::unique_ptr<CSession> m_pSession;
};
