#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "CameraDescriptor.h"
#include "LocalTime.h"

/**
 * @brief Why a set has no image of a camera.
 */
enum class MissingReason
{
    NotConnected, ///< The connection to the camera was lost when the set was requested
    Inspecting,   ///< The inspection workspace was using the camera
    NoImage,      ///< The image did not arrive in time
    NotSaved      ///< The image arrived but could not be saved
};

/**
 * @brief What a set has of one camera.
 */
struct SetShot
{
    CameraDescriptor camera;              ///< The camera
    std::filesystem::path image;          ///< Full path of the saved image, empty when `missing` has a value
    std::optional<MissingReason> missing; ///< Why there is no saved image, or nothing when there is one
    std::optional<int> clockNumber;       ///< Number of the clock that the camera followed, from 1 and with a meaning only in this set, or nothing when no image arrived or the camera followed none
    std::optional<int64_t> cameraTimeNs;  ///< Time that the camera wrote into the image when the exposure ended, in ns of that clock, or nothing exactly when `clockNumber` is
    std::optional<double> exposureMs;     ///< Exposure time of the image in ms, or nothing when no image arrived
    std::optional<double> gainDb;         ///< Gain of the image in dB, or nothing when no image arrived

    bool operator==(const SetShot&) const = default;
};

/**
 * @brief The images that several cameras captured together, without their pixels.
 */
struct SyncSet
{
    size_t number = 0;          ///< Number of the set in its folder, from 1
    LocalTime requestedAt;      ///< When the first signal was sent, to the millisecond
    std::vector<SetShot> shots; ///< One for each checked camera in the order of the list, also for those without an image

    bool operator==(const SyncSet&) const = default;
};

/**
 * @brief How far apart the cameras of a set captured.
 */
struct SetSpread
{
    std::optional<double> milliseconds; ///< Largest difference between cameras that followed the same clock, in ms, or nothing when it cannot be measured
    bool bSplit = false;                ///< The cameras whose images arrived followed more than one clock, which can be so even when nothing could be measured
};

namespace sets
{
inline constexpr double TARGET_SPREAD_MS = 1.0; ///< Most that the cameras of a set are meant to be apart

/**
 * @brief Number the clocks of a set in the order in which they first appear.
 * @param clocks Name of the clock that each camera followed, in the order of the set, or nothing for one whose image did not arrive or that followed none.
 * @return Number of the clock of each camera, from 1, or nothing where there was no name.
 */
[[nodiscard]] std::vector<std::optional<int>> NumberClocks(std::span<const std::optional<std::string>> clocks);

/**
 * @brief Measure how far apart the cameras of a set started to expose, which is the time in their images minus the exposure time.
 * @param set Set to measure, of which only the cameras whose images arrived count, even if they could not be saved.
 * @return Whether these cameras followed more than one clock, and the largest difference within one clock, which has no value when one of them followed no clock or no two of them followed the same one.
 */
[[nodiscard]] SetSpread MeasureSpread(const SyncSet& set);

/**
 * @brief Count the images of a set that were saved.
 * @param set Set to count in.
 * @return Number of cameras that are not missing.
 */
[[nodiscard]] size_t CountSaved(const SyncSet& set) noexcept;

/**
 * @brief Write a time the way the record of the sets and the log have it, with the milliseconds that the files of references and presets leave out.
 * @param time Time to write.
 * @return Time in ISO 8601, such as `2026-12-29T14:03:26.412+09:00`.
 */
[[nodiscard]] std::string FormatTime(const LocalTime& time);
} // namespace sets
