#pragma once

#include <filesystem>
#include <optional>

/**
 * @brief Where the program keeps its files. A folder may not exist yet.
 */
struct AppFolders
{
    std::filesystem::path program;  ///< Folder of the program, with the settings, the references and the presets of the cameras
    std::filesystem::path results;  ///< Folder of the saved results, in the one of the program
    std::filesystem::path logs;     ///< Folder of the log files, in the one of the program
    std::filesystem::path captures; ///< Folder of the captured images, outside the one of the program
};

/**
 * @brief Find where the files of the person who started the program belong.
 * @return The folders, or nothing when the environment variable `HOME` has no full path.
 */
[[nodiscard]] std::optional<AppFolders> ResolveAppFolders();
