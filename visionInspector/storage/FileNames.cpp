#include "FileNames.h"

#include <cstddef>
#include <filesystem>
#include <format>
#include <string>
#include <system_error>

#include "LocalTime.h"

/** @brief Tell whether a new file or folder at this path would meet another one. */
static bool IsTaken(const std::filesystem::path& path) noexcept
{
    std::error_code error;
    // Does not follow a link, because one that leads nowhere has the name too. What cannot be looked up
    // counts as free, so the search ends and the caller sees the problem when it writes.
    return std::filesystem::exists(std::filesystem::symlink_status(path, error));
}

std::string files::FormatTimeName(const LocalTime& time)
{
    return std::format("{:04}-{:02}-{:02}_{:02}-{:02}-{:02}", time.iYear, time.iMonth, time.iDay, time.iHour, time.iMinute, time.iSecond);
}

std::filesystem::path files::FindFreePath(const std::filesystem::path& folder, const std::string& sStem, const std::string& sSuffix)
{
    std::filesystem::path path = folder / (sStem + sSuffix);
    for (size_t number = 2; IsTaken(path); ++number)
    {
        path = folder / std::format("{}-{}{}", sStem, number, sSuffix);
    }

    return path;
}
