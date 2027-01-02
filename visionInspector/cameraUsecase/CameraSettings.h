#pragma once

#include <cstdint>
#include <optional>
#include <string>

/**
 * @brief A setting of a camera that a person can change.
 */
enum class CameraSetting
{
    Exposure,   ///< Exposure time in ms
    Gain,       ///< Gain in dB
    FrameRate,  ///< Images per second
    BalanceRed, ///< White balance of red, as a number of the camera that is not a ratio
    BalanceBlue ///< White balance of blue, as a number of the camera that is not a ratio
};

/**
 * @brief The value that a camera uses for a setting, in the unit of the setting, with the range that the camera tells.
 */
struct SettingValue
{
    double value = 0.0;   ///< Value exactly as the camera uses it
    double minimum = 0.0; ///< Smallest value that the camera takes
    double maximum = 0.0; ///< Largest value that the camera takes

    bool operator==(const SettingValue&) const = default;
};

/**
 * @brief The white balance of a color camera.
 */
struct WhiteBalance
{
    SettingValue red;  ///< Value of `CameraSetting::BalanceRed`
    SettingValue blue; ///< Value of `CameraSetting::BalanceBlue`

    bool operator==(const WhiteBalance&) const = default;
};

/**
 * @brief The values that a camera uses for all its settings.
 */
struct CameraSettings
{
    SettingValue exposure;               ///< Value of `CameraSetting::Exposure`
    SettingValue gain;                   ///< Value of `CameraSetting::Gain`
    SettingValue frameRate;              ///< Value of `CameraSetting::FrameRate`
    std::optional<WhiteBalance> balance; ///< White balance, or nothing for a camera without color

    bool operator==(const CameraSettings&) const = default;
};

/**
 * @brief Who changed a value of a camera.
 */
enum class ChangedBy
{
    User,   ///< A person, on the screen
    Program ///< The program on its own, so that it can show or capture images
};

/**
 * @brief When a camera captures an image.
 */
enum class ShootingMode
{
    Continuous, ///< One image after the other, without being asked
    OnRequest,  ///< Only when the program asks for an image
    OnSignal    ///< Only when a signal comes from its port, together with the other cameras that wait for one there
};

/**
 * @brief How a camera was set to capture, in the words of the camera, to give it back later.
 */
struct ShootingSetup
{
    std::string sMode;           ///< Whether the camera waits for a signal before it captures
    std::string sSignalSource;   ///< Where that signal comes from
    int64_t signalGroupKey = 0;  ///< Number that a signal from the port has to carry for the camera to obey it
    int64_t signalGroupMask = 0; ///< Bits of which such a signal has to carry at least one; the camera does not tell the third key of a signal, so it is not here

    bool operator==(const ShootingSetup&) const = default;
};
