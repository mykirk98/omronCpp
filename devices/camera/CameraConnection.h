#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>

#include <spdlog/fwd.h>

#include "CameraFailure.h"
#include "CameraValue.h"
#include "GrabbedFrame.h"

/**
 * @brief Connection to one camera, which one thread at a time may use. Destroying the object stops the capture and disconnects the camera, but puts none of its settings back.
 */
class CCameraConnection final
{
public:
    using FrameHandler = std::function<void(const GrabbedFrame& frame)>;

    ~CCameraConnection();

    CCameraConnection(const CCameraConnection&) = delete;
    CCameraConnection& operator=(const CCameraConnection&) = delete;
    CCameraConnection(CCameraConnection&&) = delete;
    CCameraConnection& operator=(CCameraConnection&&) = delete;

    /**
     * @brief Connect to one camera without starting a capture and without changing any other camera.
     * @param sSerialNumber Serial number of the camera, which gets its address from `CAMERA_MAP` if this computer can reach it there and keeps every other setting
     * @param timeout Time to find the camera and to connect to it, after which no further attempt begins and the failure is `TimedOut`
     * @param stopToken Makes the failure `Stopped`, once the attempt that is under way has ended
     * @param pLogger Logger for the progress of the connection and for failures that no caller learns of, never null
     * @return The connection, never null, or the failure, which is not logged
     */
    [[nodiscard]] static std::expected<std::unique_ptr<CCameraConnection>, CameraFailure> Open(const std::string& sSerialNumber, std::chrono::milliseconds timeout, std::stop_token stopToken, std::shared_ptr<spdlog::logger> pLogger);

    /**
     * @brief Tell which images the camera sent when it was connected.
     * @return Format of the images
     */
    [[nodiscard]] const ImageFormat& GetFormat() const noexcept;

    /**
     * @brief Ask the camera which number it uses now and which ones it accepts.
     * @param id Number to read; a monochrome camera has no `BalanceRed` and no `BalanceBlue`
     * @return The number and its range, or the failure, which is not logged and is `TimedOut` within a second when the camera does not answer
     */
    [[nodiscard]] std::expected<CameraValueState, CameraFailure> ReadValue(CameraValueId id);

    /**
     * @brief Make the camera use another number, which it may round.
     * @param id Number to change; a monochrome camera has no `BalanceRed` and no `BalanceBlue`
     * @param value New number in the unit of `id`, within the range that `ReadValue` returns
     * @return Nothing, or the failure, which is not logged and is `TimedOut` within a second when the camera does not answer
     */
    [[nodiscard]] std::expected<void, CameraFailure> WriteValue(CameraValueId id, double value);

    /**
     * @brief Make a color camera fit its white balance to the scene once, without waiting for the end.
     * @return Nothing, or the failure, which is not logged and is `TimedOut` within a second when the camera does not answer
     */
    [[nodiscard]] std::expected<void, CameraFailure> StartWhiteBalance();

    /**
     * @brief Ask the camera whether it is still fitting its white balance.
     * @return Whether it is, or the failure, which is not logged and is `TimedOut` within a second when the camera does not answer
     */
    [[nodiscard]] std::expected<bool, CameraFailure> IsWhiteBalanceRunning();

    /**
     * @brief Make the camera stop fitting its white balance.
     * @return Nothing, or the failure, which is not logged and is `TimedOut` within a second when the camera does not answer
     */
    [[nodiscard]] std::expected<void, CameraFailure> StopWhiteBalance();

    /**
     * @brief Ask the camera what makes it capture, to put that back later.
     * @return The trigger, or the failure, which is not logged and is `TimedOut` within a second when the camera does not answer
     */
    [[nodiscard]] std::expected<TriggerState, CameraFailure> ReadTrigger();

    /**
     * @brief Put back what makes the camera capture, without stopping a capture that runs.
     * @param trigger What `ReadTrigger` returned before `Start` changed it
     * @return Nothing, or the failure, which is not logged, is `TimedOut` within a second when the camera does not answer, and may leave only a part put back, such as a camera that still waits for a trigger
     */
    [[nodiscard]] std::expected<void, CameraFailure> WriteTrigger(const TriggerState& trigger);

    /**
     * @brief Capture in another way from now on, and drop every image that came before.
     * @param mode When the camera captures
     * @param onFrame Gets every image of `Continuous` on the thread of the SDK until the next `Start`; it must return quickly and not use this connection
     * @return Nothing, or the failure, which is not logged and after which no images come
     */
    [[nodiscard]] std::expected<void, CameraFailure> Start(CaptureMode mode, FrameHandler onFrame);

    /**
     * @brief Ask the camera for one image while it captures `OnRequest`, and drop every image that came before.
     * @return Nothing, or the failure, which is not logged and is `TimedOut` within a second when the camera does not answer
     */
    [[nodiscard]] std::expected<void, CameraFailure> Trigger();

    /**
     * @brief Wait for the image that the camera was asked for.
     * @param timeout Time after which the failure is `TimedOut`
     * @return The newest image, or the failure, which is not logged
     */
    [[nodiscard]] std::expected<GrabbedFrame, CameraFailure> WaitForImage(std::chrono::milliseconds timeout);

    /**
     * @brief Count the images that the camera captured but this computer did not receive, which any thread may do while others arrive.
     * @return Number missing between the images that arrived after each `Start`, added up since the connection; no failure, because the camera is not asked
     */
    [[nodiscard]] std::expected<uint64_t, CameraFailure> ReadLostFrameCount();

private:
    class CSession;

    /**
     * @param pSession Session with the connected camera, never null
     */
    explicit CCameraConnection(std::unique_ptr<CSession> pSession) noexcept;

    std::unique_ptr<CSession> m_pSession;
};
