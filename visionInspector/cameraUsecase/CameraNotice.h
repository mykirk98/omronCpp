#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "CameraDescriptor.h"
#include "CameraSettings.h"
#include "Notice.h"

class ILogger;

/**
 * @brief Notice that the program cannot show the images of a camera and did not connect to it.
 */
struct PixelFormatNotSupported
{
    CameraDescriptor camera;  ///< The camera
    std::string sPixelFormat; ///< Name of its pixel format, as the camera tells it
};

/**
 * @brief Notice that the images of a connected camera stopped arriving.
 */
struct CameraLost
{
    CameraDescriptor camera; ///< The camera
};

/**
 * @brief Notice that a camera sent images which the computer did not receive whole.
 */
struct ImagesNotReceived
{
    CameraDescriptor camera; ///< The camera
    uint64_t lostCount = 0;  ///< Number of those images
};

/**
 * @brief Notice that a camera did not take a value.
 */
struct CameraValueNotChanged
{
    CameraDescriptor camera;                         ///< The camera
    CameraSetting setting = CameraSetting::Exposure; ///< Setting that did not change
    double usedValue = 0.0;                          ///< Value that the camera uses, in the unit of the setting
};

/**
 * @brief Notice that a camera could not adjust its white balance in time.
 */
struct WhiteBalanceNotDone
{
    CameraDescriptor camera; ///< The camera
};

/**
 * @brief Notice that a value of a saved preset was not sent because the camera does not take it.
 */
struct PresetValueOutOfRange
{
    std::string sPresetName;                         ///< Name of the preset
    CameraSetting setting = CameraSetting::Exposure; ///< Setting whose value was not sent
    CameraDescriptor camera;                         ///< The camera
};

/**
 * @brief Notice that some cameras of a set sent no image.
 */
struct SetImageNotArrived
{
    size_t setNumber = 0;                 ///< Number of the set
    std::vector<std::string> cameraNames; ///< Names of the cameras without an image
    size_t savedCount = 0;                ///< Number of the images that arrived and were saved
};

/**
 * @brief Notice that images of a set could not be written to the disk.
 */
struct SetNotSaved
{
    size_t setNumber = 0;         ///< Number of the set
    std::filesystem::path folder; ///< Folder that could not be written to
};

/**
 * @brief Notice that there is no set because no camera sent an image.
 */
struct SetNotCaptured
{
};

/**
 * @brief Notice that the program has no presets because the saved ones could not be read.
 */
struct PresetsUnreadable
{
};

/**
 * @brief A problem that the camera workspace tells a person about, with the values that its text shows.
 */
using CameraNotice = std::variant<CameraNotFound, CameraNotConnected, PixelFormatNotSupported, CameraLost,
                                  ImagesNotReceived, CameraValueNotChanged, WhiteBalanceNotDone, PresetValueOutOfRange,
                                  SetImageNotArrived, SetNotSaved, SetNotCaptured, DiskSpaceLow,
                                  PresetsUnreadable, UnexpectedError>;

/**
 * @brief Tell a notice about an error from one that only informs.
 * @param notice Notice to look at.
 */
[[nodiscard]] bool IsErrorCameraNotice(const CameraNotice& notice) noexcept;

/**
 * @brief Log a problem as one line with its name, the values of its notice and its cause.
 * @param logger Logger that gets the line, as an error or a warning depending on the notice.
 * @param notice Notice that a person gets.
 * @param cause Why it happened, in more detail than the notice tells.
 */
void LogCameraNotice(ILogger& logger, const CameraNotice& notice, std::string_view cause);
