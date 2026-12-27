#pragma once

#include <optional>

/**
 * @brief How strictly images are judged, from `LOWEST` to `HIGHEST`. An image that is NG at one level is NG at every higher level.
 */
class CSensitivity final
{
public:
    static constexpr int LOWEST = 1;
    static constexpr int HIGHEST = 10;
    static constexpr int INITIAL = 5;

    CSensitivity() noexcept;

    /**
     * @brief Make a sensitivity from a number that may be out of range, such as one read from a file.
     * @param iLevel Level, valid from `LOWEST` to `HIGHEST`.
     * @return The sensitivity, or nothing when the level is out of range.
     */
    [[nodiscard]] static std::optional<CSensitivity> FromLevel(int iLevel) noexcept;

    /**
     * @brief Read the sensitivity as a number.
     * @return Level from `LOWEST` to `HIGHEST`.
     */
    [[nodiscard]] int GetLevel() const noexcept;

    bool operator==(const CSensitivity&) const = default;

private:
    explicit CSensitivity(int iLevel) noexcept;

    int m_iLevel;
};
