#pragma once

#include <filesystem>
#include <string>

struct LocalTime;

namespace files
{
/**
 * @brief Name a file or a folder after a moment, so that sorting by name sorts by time.
 * @param time Moment on the clock of the computer.
 * @return Name without an extension, such as `2026-12-27_13-03-26`.
 */
[[nodiscard]] std::string FormatTimeName(const LocalTime& time);

/**
 * @brief Find a path that no file and no folder has yet, without creating anything.
 * @param folder Folder of the path, which does not have to exist.
 * @param sStem Name without its end.
 * @param sSuffix End of the name, such as `.csv`, or an empty text.
 * @return Path with the stem as it is or, when that is taken, with the first free one of `-2`, `-3` and so on after the stem; another program can still take it before the caller does.
 */
[[nodiscard]] std::filesystem::path FindFreePath(const std::filesystem::path& folder, const std::string& sStem, const std::string& sSuffix);
} // namespace files
