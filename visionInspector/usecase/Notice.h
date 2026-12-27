#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <variant>

#include "Mode.h"

class ILogger;

/**
 * @brief Notice after a search that found no camera.
 */
struct CameraNotFound
{
};

/**
 * @brief Notice that the program could not connect to the selected camera.
 */
struct CameraNotConnected
{
    std::string sCameraName; ///< Name of the camera, as the list of cameras shows it
};

/**
 * @brief Notice that the inspection stopped because the camera sent no image in time.
 */
struct ImageNotArrived
{
    size_t capturedCount = 0; ///< Number of images captured until then, which are kept
};

/**
 * @brief Notice that the inspection stopped because the light could not be turned on or off.
 */
struct LightNotResponding
{
};

/**
 * @brief Notice that the inspection stopped because a captured image could not be written to the disk.
 */
struct ImageNotSaved
{
    std::filesystem::path folder; ///< Folder that could not be written to
};

/**
 * @brief Notice that no image can be captured until there is more space on the disk.
 */
struct DiskSpaceLow
{
    uint64_t availableBytes = 0; ///< Space left on the disk, in bytes
};

/**
 * @brief Notice that no result file could be written.
 */
struct ResultNotSaved
{
    std::filesystem::path folder; ///< Folder that could not be written to
};

/**
 * @brief Notice that the inspection skipped images because it could not read them.
 */
struct ImagesUnreadable
{
    size_t unreadableCount = 0; ///< Number of images that could not be read
    size_t inspectedCount = 0;  ///< Number of the other images, which were inspected
};

/**
 * @brief Notice that a person selected a folder without image files.
 */
struct FolderHasNoImages
{
};

/**
 * @brief Notice at the start of the program that the image folder of the last time is gone.
 */
struct LastFolderMissing
{
    std::filesystem::path folder; ///< Full path of the missing folder
};

/**
 * @brief Notice that a mode needs a new reference because the saved one could not be read.
 */
struct ReferenceUnreadable
{
    Mode mode = Mode::Dataset; ///< Mode that has no reference now
};

/**
 * @brief Notice that the program started with the initial settings because the saved ones could not be read.
 */
struct SettingsUnreadable
{
};

/**
 * @brief Notice that the work stopped because of an error that nobody expected.
 */
struct UnexpectedError
{
    std::filesystem::path logFile; ///< Full path of the log file, which holds the details
};

/**
 * @brief A problem that the program tells a person about, with the values that its text shows.
 */
using Notice = std::variant<CameraNotFound, CameraNotConnected, ImageNotArrived, LightNotResponding,
                            ImageNotSaved, DiskSpaceLow, ResultNotSaved, ImagesUnreadable,
                            FolderHasNoImages, LastFolderMissing, ReferenceUnreadable, SettingsUnreadable,
                            UnexpectedError>;

/**
 * @brief Tell a notice about an error from one that only informs.
 * @param notice Notice to look at.
 */
[[nodiscard]] bool IsErrorNotice(const Notice& notice) noexcept;

/**
 * @brief Log a problem as one line with its name, the values of its notice and its cause.
 * @param logger Logger that gets the line, as an error or a warning depending on the notice.
 * @param notice Notice that a person gets.
 * @param cause Why it happened, in more detail than the notice tells.
 */
void LogNotice(ILogger& logger, const Notice& notice, std::string_view cause);
