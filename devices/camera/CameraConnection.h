#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <spdlog/fwd.h>

#include "CameraFailure.h"
#include "CameraValue.h"
#include "GrabbedFrame.h"

class CGigECamera;

/**
 * @brief Connection to one camera from `CCameraHub::Open`, which one thread at a time may use, also while others use other connections or the hub. Destroying the object stops the capture and disconnects the camera, but puts none of its settings back.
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
     * @param bSignalKeys Whether to put the keys of a signal back too, of which the one that the camera does not tell becomes 0, or to leave them alone because `Start` never captured `OnSignal`
     * @return Nothing, or the failure, which is not logged and is the first of what the camera rejected, with everything else that it accepts put back, or nothing when that was the selector of the trigger, or is `TimedOut` within a second when the camera does not answer, which then may still wait for a trigger
     */
    [[nodiscard]] std::expected<void, CameraFailure> WriteTrigger(const TriggerState& trigger, bool bSignalKeys);

    /**
     * @brief Ask the camera whether it matches its clock to those of other cameras.
     * @return Whether it does, or the failure, which is not logged and is `TimedOut` within a second when the camera does not answer
     */
    [[nodiscard]] std::expected<bool, CameraFailure> ReadClockSync();

    /**
     * @brief Make the camera match its clock to those of other cameras, which takes it about 20 seconds, or stop that.
     * @param bOn Whether it does from now on
     * @return Nothing, or the failure, which is not logged and is `TimedOut` within a second when the camera does not answer
     */
    [[nodiscard]] std::expected<void, CameraFailure> WriteClockSync(bool bOn);

    /**
     * @brief Ask the camera which clock it follows, its own or that of another camera.
     * @return Name of the clock, equal for all cameras that follow it, or nothing while the camera follows none yet or does not match its clock, or the failure, which is not logged and is `TimedOut` within a second when the camera does not answer
     */
    [[nodiscard]] std::expected<std::optional<std::string>, CameraFailure> ReadClock();

    /**
     * @brief Capture in another way from now on, and drop every image that came before.
     * @param mode When the camera captures
     * @param onFrame Gets every image of `Continuous` on the thread of the SDK until the next `Start`; it must return quickly and not use this connection
     * @return Nothing, or the failure, which is not logged and after which no images come, although the camera may have some of the keys of `OnSignal`
     */
    [[nodiscard]] std::expected<void, CameraFailure> Start(CaptureMode mode, FrameHandler onFrame);

    /**
     * @brief Ask the camera for one image while it captures `OnRequest`, and drop every image that came before.
     * @return Nothing, or the failure, which is not logged and is `TimedOut` within a second when the camera does not answer
     */
    [[nodiscard]] std::expected<void, CameraFailure> Trigger();

    /**
     * @brief Wait for the image that the camera was asked for, or that a signal of `CCameraHub::SendSignals` made it capture.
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
    // Only the hub can connect, because it knows the networks and when no other thread uses them.
    friend class CCameraHub;

    using Connector = std::function<std::expected<void, CameraFailure>(CGigECamera& camera)>;

    class CSession;

    /**
     * @brief Connect a new object to a camera and read which images it sends.
     * @param connect Connects the camera that it gets, and returns or throws why it could not
     * @param pLogger Logger for the progress of the camera and for failures that no caller learns of, never null
     * @return The connection, never null, or the failure, which is not logged
     */
    [[nodiscard]] static std::expected<std::unique_ptr<CCameraConnection>, CameraFailure> Make(const Connector& connect, std::shared_ptr<spdlog::logger> pLogger);

    /**
     * @param pSession Session with the connected camera, never null
     */
    explicit CCameraConnection(std::unique_ptr<CSession> pSession) noexcept;

    std::unique_ptr<CSession> m_pSession;
};
