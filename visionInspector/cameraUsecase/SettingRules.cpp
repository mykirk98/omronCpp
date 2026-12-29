#include "SettingRules.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string_view>

#include "CameraSettings.h"

/** @brief Drop the fraction of a frame rate, but keep at least one image per second. */
static int DropFraction(double frameRate) noexcept
{
    return std::max(1, static_cast<int>(frameRate));
}

std::optional<int> tuning::GetInitialFrameRate(size_t bytesPerFrame, double currentFrameRate) noexcept
{
    const int iFrameRate = DropFraction(INITIAL_BYTES_PER_SECOND / static_cast<double>(bytesPerFrame));
    if (currentFrameRate < iFrameRate)
    {
        return std::nullopt;
    }

    return iFrameRate;
}

int tuning::GetWholeFrameRate(double frameRate) noexcept
{
    return std::max(1, static_cast<int>(std::lround(frameRate)));
}

int tuning::HalveFrameRate(double frameRate) noexcept
{
    return std::max(1, GetWholeFrameRate(frameRate) / 2);
}

SettingValue tuning::GetAdjustable(CameraSetting setting, const SettingValue& cameraValue) noexcept
{
    if (setting == CameraSetting::Exposure)
    {
        return {.value = std::min(cameraValue.value, LONGEST_EXPOSURE_MS),
                .minimum = cameraValue.minimum,
                .maximum = std::min(cameraValue.maximum, LONGEST_EXPOSURE_MS)};
    }

    if (setting == CameraSetting::FrameRate)
    {
        // The camera takes nothing above its largest rate, which is below one image per second during a long exposure.
        const int iMaximum = DropFraction(cameraValue.maximum);
        return {.value = static_cast<double>(std::min(GetWholeFrameRate(cameraValue.value), iMaximum)),
                .minimum = 1.0,
                .maximum = static_cast<double>(iMaximum)};
    }

    return cameraValue;
}

double tuning::GetShownValue(CameraSetting setting, const SettingValue& cameraValue) noexcept
{
    // An exposure time above the range on the screen is still the one that the camera uses.
    return setting == CameraSetting::FrameRate ? GetAdjustable(setting, cameraValue).value : cameraValue.value;
}

bool tuning::IsAccepted(const SettingValue& cameraValue, double value) noexcept
{
    return cameraValue.minimum <= value && value <= cameraValue.maximum;
}

const SettingValue* tuning::FindValue(const CameraSettings& settings, CameraSetting setting) noexcept
{
    switch (setting)
    {
    case CameraSetting::Exposure:
        return &settings.exposure;
    case CameraSetting::Gain:
        return &settings.gain;
    case CameraSetting::FrameRate:
        return &settings.frameRate;
    case CameraSetting::BalanceRed:
        return settings.balance ? &settings.balance->red : nullptr;
    case CameraSetting::BalanceBlue:
        return settings.balance ? &settings.balance->blue : nullptr;
    }

    return nullptr;
}

// The names are those of docs/camera/data-model.md, section 5.
std::string_view tuning::GetSettingKey(CameraSetting setting) noexcept
{
    switch (setting)
    {
    case CameraSetting::Exposure:
        return "exposure_ms";
    case CameraSetting::Gain:
        return "gain_db";
    case CameraSetting::FrameRate:
        return "frames_per_second";
    case CameraSetting::BalanceRed:
        return "balance_red";
    case CameraSetting::BalanceBlue:
        return "balance_blue";
    }

    return {};
}
