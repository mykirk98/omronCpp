#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

/**
 * @brief Setting of a camera that is a number.
 */
enum class CameraValueId
{
    ExposureMs, ///< Exposure time in milliseconds
    GainDb,     ///< Gain in dB
    FrameRate,  ///< Images that the camera captures each second
    BalanceRed, ///< Red of the white balance, a number without a unit whose range depends on the model
    BalanceBlue ///< Blue of the white balance, like `BalanceRed`
};

/**
 * @brief Number that a camera uses now, and the range that it accepts.
 */
struct CameraValueState
{
    double value = 0.0;   ///< Number in the unit of its `CameraValueId`
    double minimum = 0.0; ///< Smallest number that the camera accepts
    double maximum = 0.0; ///< Largest number that the camera accepts
};

/**
 * @brief What makes a camera capture, in the words of the camera.
 */
struct TriggerState
{
    std::string sMode;     ///< Whether it waits for a trigger, such as `On`
    std::string sSource;   ///< Where the trigger comes from, such as `Software`
    int64_t groupKey = 0;  ///< Number that a signal has to carry for the camera to obey it
    int64_t groupMask = 0; ///< Bits of which a signal has to carry at least one; the third key of a signal is not here, because the camera does not tell it
};

/**
 * @brief When a camera captures.
 */
enum class CaptureMode
{
    Continuous, ///< One image after another
    OnRequest,  ///< One image each time it is asked to
    OnSignal    ///< One image for each signal of its network port, together with the other cameras that wait for one there
};

/**
 * @brief Kind of pixels that a camera sends.
 */
enum class PixelClass
{
    Mono8,  ///< Monochrome with 8 bits
    Bayer8, ///< Bayer pattern of any order with 8 bits
    Other   ///< Anything else
};

/**
 * @brief Images that a camera sends.
 */
struct ImageFormat
{
    int iWidth = 0;                            ///< Width in pixels
    int iHeight = 0;                           ///< Height in pixels
    PixelClass pixelClass = PixelClass::Other; ///< Kind of the pixels
    std::string sPixelFormat;                  ///< Name that the camera gives the format, such as `BayerRG8`
    size_t bytesPerFrame = 0;                  ///< Bytes that the camera sends for each image
};
