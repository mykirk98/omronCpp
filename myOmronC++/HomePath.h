#pragma once

#include <string>
#include <string_view>

namespace path
{

/**
 * @brief Replace a leading `~` in a path with the home directory.
 * @param rawPath Path as written in the configuration; only `~` alone or `~/...` is expanded.
 * @param homeDirectory Absolute path of the user's home directory, without a trailing slash.
 * @return The path with the leading `~` replaced, or the same path when it has none.
 */
[[nodiscard]] std::string ExpandHome(std::string_view rawPath, std::string_view homeDirectory);

} // namespace path
