#pragma once

#include <filesystem>
#include <string>

/**
 * @brief Why a file could not be written.
 */
struct StorageFailure
{
    std::filesystem::path folder; ///< Folder that could not be written to, which the notice shows
    std::string sCause;           ///< Cause for the log
};
