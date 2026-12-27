#pragma once

#include <filesystem>

#include <QString>

/**
 * @brief Write a path for a person to read.
 * @param path Path of a file or a folder.
 * @return The whole path as it is, not shortened.
 */
[[nodiscard]] QString GetPathText(const std::filesystem::path& path);
