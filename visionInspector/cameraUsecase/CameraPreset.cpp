#include "CameraPreset.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

// The names and the ranges are those of docs/camera/data-model.md, section 3.
static constexpr size_t MAXIMUM_NAME_BYTES = 4000;
// Besides the usual ones, the no-break space, which Option and the space bar type on macOS, and the wide space of East Asian text.
static constexpr std::array<std::string_view, 6> BLANKS{" ", "\t", "\n", "\r", "\u00A0", "\u3000"};

namespace
{
struct Check
{
    std::string sName;   ///< Name of the value in the preset file
    bool bValid = false; ///< The value is in its range
};
} // namespace

/** @brief Tell whether this is a control character other than a tab or a line break. */
static bool IsForbidden(char c) noexcept
{
    const bool bControl = (c >= '\0' && c < ' ') || c == '\x7f';
    return bControl && c != '\t' && c != '\n' && c != '\r';
}

static bool IsName(std::string_view trimmed) noexcept
{
    return !trimmed.empty() && trimmed.size() <= MAXIMUM_NAME_BYTES && std::ranges::none_of(trimmed, IsForbidden);
}

static bool IsFiniteAboveZero(double value) noexcept
{
    return std::isfinite(value) && value > 0.0;
}

static bool IsFiniteFromZero(double value) noexcept
{
    return std::isfinite(value) && value >= 0.0;
}

/** @brief Find the first value that is out of its range, in the order of the preset file. */
static std::optional<std::string> FindWrongValue(const PresetData& data)
{
    const std::array checks{
        Check{"model", !data.sModel.empty()},
        Check{"name", IsName(data.sName)},
        Check{"exposure_ms", IsFiniteAboveZero(data.exposureMs)},
        Check{"gain_db", std::isfinite(data.gainDb)},
        Check{"frames_per_second", data.iFramesPerSecond >= 1},
        Check{"balance_red", !data.balance || IsFiniteFromZero(data.balance->red)},
        Check{"balance_blue", !data.balance || IsFiniteFromZero(data.balance->blue)}};
    const auto wrong = std::ranges::find(checks, false, &Check::bValid);
    return wrong == checks.end() ? std::nullopt : std::optional{wrong->sName};
}

/** @brief Cut one blank off an end of a text, unless there is none. */
static bool CutBlank(std::string_view& text) noexcept
{
    for (const std::string_view blank : BLANKS)
    {
        if (text.starts_with(blank))
        {
            text.remove_prefix(blank.size());
            return true;
        }

        if (text.ends_with(blank))
        {
            text.remove_suffix(blank.size());
            return true;
        }
    }

    return false;
}

CCameraPreset::CCameraPreset(PresetData data) noexcept
    : m_data{std::move(data)}
{
}

std::expected<CCameraPreset, std::string> CCameraPreset::Create(PresetData data)
{
    data.sName = presets::TrimName(data.sName);
    if (std::optional<std::string> wrongValue = FindWrongValue(data); wrongValue.has_value())
    {
        return std::unexpected{std::move(*wrongValue)};
    }

    return CCameraPreset{std::move(data)};
}

const PresetData& CCameraPreset::GetData() const noexcept
{
    return m_data;
}

std::string presets::TrimName(std::string_view name)
{
    std::string_view rest = name;
    while (CutBlank(rest))
    {
    }
    return std::string{rest};
}
