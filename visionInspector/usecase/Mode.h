#pragma once

#include <string_view>

/**
 * @brief Where the images to inspect come from. Each mode has its own list and its own reference.
 */
enum class Mode
{
    Dataset, ///< A folder of image files
    Live     ///< A camera
};

/**
 * @brief Name a mode the way the settings file and the log do.
 * @param mode Mode to name.
 * @return Name in lower case, never empty.
 */
[[nodiscard]] std::string_view GetModeName(Mode mode) noexcept;
