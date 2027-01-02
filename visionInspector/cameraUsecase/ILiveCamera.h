#pragma once

#include <chrono>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>

#include "CameraError.h"
#include "CameraFormat.h"
#include "CameraFrame.h"
#include "CameraSettings.h"

/**
 * @brief A connected camera, used by one thread at a time while others use other cameras, whose functions for values end within a second, with `TimedOut` when it does not answer. Destroying the object disconnects the camera and leaves its values as they are.
 */
class ILiveCamera
{
public:
    virtual ~ILiveCamera() = default;

    ILiveCamera(const ILiveCamera&) = delete;
    ILiveCamera& operator=(const ILiveCamera&) = delete;
    ILiveCamera(ILiveCamera&&) = delete;
    ILiveCamera& operator=(ILiveCamera&&) = delete;

    /**
     * @brief Tell what images the camera sends.
     * @return Format that the camera had when it was connected.
     */
    [[nodiscard]] virtual const CameraFormat& GetFormat() const noexcept = 0;

    /**
     * @brief Read the value that the camera uses for a setting.
     * @param setting Setting to read; those of the white balance only for a camera with `PixelKind::Bayer8`.
     * @return Value and range in the unit of the setting, or why they could not be read.
     */
    [[nodiscard]] virtual std::expected<SettingValue, CameraError> Read(CameraSetting setting) = 0;

    /**
     * @brief Send a value to the camera, which may then use a slightly different one or change other settings with it.
     * @param setting Setting to change; those of the white balance only for a camera with `PixelKind::Bayer8`.
     * @param value New value in the unit of the setting.
     * @return Nothing, or why the value did not change, which is `Failed` when the camera does not take it.
     */
    [[nodiscard]] virtual std::expected<void, CameraError> Write(CameraSetting setting, double value) = 0;

    /**
     * @brief Let the camera adjust its white balance once to what it sees now, without waiting for the end.
     * @return Nothing, or why the camera did not start.
     */
    [[nodiscard]] virtual std::expected<void, CameraError> StartWhiteBalance() = 0;

    /**
     * @brief Tell whether the camera is still adjusting its white balance.
     * @return Whether it is, or why that could not be read.
     */
    [[nodiscard]] virtual std::expected<bool, CameraError> IsWhiteBalanceRunning() = 0;

    /**
     * @brief Let the camera give up adjusting its white balance.
     * @return Nothing, or why the camera could not be told.
     */
    [[nodiscard]] virtual std::expected<void, CameraError> StopWhiteBalance() = 0;

    /**
     * @brief Read when the camera captures an image, to restore it later.
     * @return Setup in the words of the camera, or why it could not be read.
     */
    [[nodiscard]] virtual std::expected<ShootingSetup, CameraError> ReadShooting() = 0;

    /**
     * @brief Give the camera back the setup that it had.
     * @param setup Setup that `ReadShooting` gave.
     * @param bSignalKeys Whether it gets back the keys of a signal too, where the one that it does not tell becomes 0; otherwise they stay as they are, as in a camera that never shot `OnSignal`.
     * @return Nothing, or why the camera does not have that setup now.
     */
    [[nodiscard]] virtual std::expected<void, CameraError> RestoreShooting(const ShootingSetup& setup, bool bSignalKeys) = 0;

    /**
     * @brief Tell whether the camera matches its clock to those of other cameras.
     * @return Whether it does, or why that could not be read.
     */
    [[nodiscard]] virtual std::expected<bool, CameraError> ReadClockSync() = 0;

    /**
     * @brief Let the camera match its clock to those of other cameras, which takes it about 20 seconds, or let it stop that.
     * @param bOn Whether it does from now on.
     * @return Nothing, or why the camera could not be told.
     */
    [[nodiscard]] virtual std::expected<void, CameraError> WriteClockSync(bool bOn) = 0;

    /**
     * @brief Read which clock the camera follows.
     * @return Name of the clock, equal for all cameras that follow it, or nothing while the camera follows none yet or does not match its clock, or why it could not be read.
     */
    [[nodiscard]] virtual std::expected<std::optional<std::string>, CameraError> ReadClock() = 0;

    /**
     * @brief Set when the camera captures, start to receive its images and drop those that came before.
     * @param mode When the camera captures from now on.
     * @param onFrame Gets every image of `Continuous`, where it must not be empty, on a thread of the camera, even while another function runs, so it must return quickly and not use this camera; not used for the other modes.
     * @return Nothing, or why the camera does not capture that way, although it may have some of the keys of `OnSignal`.
     */
    [[nodiscard]] virtual std::expected<void, CameraError> Shoot(ShootingMode mode, FrameHandler onFrame) = 0;

    /**
     * @brief Ask a camera that shoots `OnRequest` for one image and drop every image that came before.
     * @return Nothing, or why the camera could not be asked.
     */
    [[nodiscard]] virtual std::expected<void, CameraError> RequestImage() = 0;

    /**
     * @brief Wait for the image that `RequestImage` asked for, or that a signal of `ICameraNetwork::SendSignals` let the camera capture.
     * @param timeout Longest time to wait, after which the error is `TimedOut`.
     * @return The image, or why there is none.
     */
    [[nodiscard]] virtual std::expected<CameraFrame, CameraError> WaitForImage(std::chrono::milliseconds timeout) = 0;

    /**
     * @brief Read how many images the camera sent that the computer did not receive whole.
     * @return Number of those images since the camera was connected, which `Shoot` does not set back, or why it could not be read.
     */
    [[nodiscard]] virtual std::expected<uint64_t, CameraError> ReadLostFrameCount() = 0;

protected:
    ILiveCamera() = default;
};
