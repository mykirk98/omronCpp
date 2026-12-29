#pragma once

#include <expected>
#include <optional>
#include <string>
#include <string_view>

#include "LocalTime.h"

/**
 * @brief The white balance of a preset, as numbers of the camera that are not ratios.
 */
struct PresetBalance
{
    double red = 0.0;  ///< Value of red, 0 or more
    double blue = 0.0; ///< Value of blue, 0 or more

    bool operator==(const PresetBalance&) const = default;
};

/**
 * @brief The values of a preset, which are saved.
 */
struct PresetData
{
    std::string sModel;                   ///< Model name of the camera that used the values, not empty
    std::string sName;                    ///< Name that a person gave the preset, without blanks at its ends
    double exposureMs = 0.0;              ///< Exposure time in ms, above 0
    double gainDb = 0.0;                  ///< Gain in dB, any finite number
    int iFramesPerSecond = 0;             ///< Images per second, at least 1
    std::optional<PresetBalance> balance; ///< White balance, or nothing for a camera without color
    LocalTime savedAt;                    ///< When the preset was saved

    bool operator==(const PresetData&) const = default;
};

/**
 * @brief Settings of a camera that a person saved under a name, for every camera of the same model.
 */
class CCameraPreset final
{
public:
    /**
     * @brief Make a preset from values that may be wrong, such as those read from a file.
     * @param data Values of the preset, whose name may still have blanks at its ends.
     * @return The preset with its name trimmed, or the name of the first wrong value as the preset file spells it.
     */
    [[nodiscard]] static std::expected<CCameraPreset, std::string> Create(PresetData data);

    /**
     * @brief Read the values that are saved.
     * @return Values that the preset was made from, with the name trimmed.
     */
    [[nodiscard]] const PresetData& GetData() const noexcept;

    bool operator==(const CCameraPreset&) const = default;

private:
    explicit CCameraPreset(PresetData data) noexcept;

    PresetData m_data;
};

namespace presets
{
/**
 * @brief Remove the blanks at both ends of a name, as a preset does with its own.
 * @param name Name in UTF-8, as a person typed it.
 * @return The name without them, empty when there is nothing else in it.
 */
[[nodiscard]] std::string TrimName(std::string_view name);
} // namespace presets
