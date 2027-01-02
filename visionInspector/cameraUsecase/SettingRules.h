#pragma once

#include <cstddef>
#include <optional>
#include <string_view>

#include "CameraSettings.h"

namespace tuning
{
inline constexpr double INITIAL_BYTES_PER_SECOND = 20'000'000.0;       ///< Most that a camera sends when it was just connected
inline constexpr double LONGEST_EXPOSURE_MS = 1000.0;                  ///< Longest exposure time that a person can set on the screen
inline constexpr std::string_view SHOOTING_MODE_KEY = "shooting_mode"; ///< Name in the log for when a camera captures, whose value is in the words of the camera
inline constexpr std::string_view CLOCK_SYNC_KEY = "clock_sync";       ///< Name in the log for whether a camera matches its clock to those of others, whose value is `true` or `false`

/**
 * @brief Choose how many images per second a camera sends when it was just connected.
 * @param bytesPerFrame Bytes that the camera sends for one image, more than 0.
 * @param currentFrameRate Images per second that the camera sends now.
 * @return Images per second, at least 1, or nothing when the camera already sends fewer and keeps its value.
 */
[[nodiscard]] std::optional<int> GetInitialFrameRate(size_t bytesPerFrame, double currentFrameRate) noexcept;

/**
 * @brief Find the whole frame rate that a camera was given, because it uses a slightly different one.
 * @param frameRate Images per second that the camera sends now.
 * @return Nearest whole number, at least 1, which can be above the range of the camera.
 */
[[nodiscard]] int GetWholeFrameRate(double frameRate) noexcept;

/**
 * @brief Halve a frame rate for a camera whose images do not all arrive.
 * @param frameRate Images per second that the camera sends now.
 * @return Half of what `GetWholeFrameRate` gives, without the fraction and at least 1.
 */
[[nodiscard]] int HalveFrameRate(double frameRate) noexcept;

/**
 * @brief Narrow a value and its range to what a person can set on the screen.
 * @param setting Setting of the value.
 * @param cameraValue Value and range that the camera tells, in the unit of the setting.
 * @return Range for the screen, with the value moved into it; whole numbers for `CameraSetting::FrameRate`.
 */
[[nodiscard]] SettingValue GetAdjustable(CameraSetting setting, const SettingValue& cameraValue) noexcept;

/**
 * @brief Find the value that a person sees for a setting, on the screen and in a notice.
 * @param setting Setting of the value.
 * @param cameraValue Value and range that the camera tells, in the unit of the setting.
 * @return Value of `GetAdjustable` for `CameraSetting::FrameRate`, and the one that the camera uses for the others.
 */
[[nodiscard]] double GetShownValue(CameraSetting setting, const SettingValue& cameraValue) noexcept;

/**
 * @brief Tell whether the camera takes a value, which can lie outside of what `GetAdjustable` gives.
 * @param cameraValue Value and range that the camera tells, in the unit of the setting.
 * @param value Value to check, in the same unit.
 */
[[nodiscard]] bool IsAccepted(const SettingValue& cameraValue, double value) noexcept;

/**
 * @brief Find one setting among all those of a camera.
 * @param settings Settings of the camera, which must outlive the result.
 * @param setting Setting to find.
 * @return Value and range of the setting, or `nullptr` for the white balance of a camera without color.
 */
[[nodiscard]] const SettingValue* FindValue(const CameraSettings& settings, CameraSetting setting) noexcept;

/**
 * @brief Name the value of a setting the way the log does.
 * @param setting Setting to name.
 * @return Name with the unit of the value, where it has one.
 */
[[nodiscard]] std::string_view GetSettingKey(CameraSetting setting) noexcept;
} // namespace tuning
