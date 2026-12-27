#pragma once

#include <filesystem>

#include <QString>
#include <QUrl>

/**
 * @brief Write a path for a person to read.
 * @param path Path of a file or a folder.
 * @return The whole path as it is, not shortened.
 */
[[nodiscard]] QString GetPathText(const std::filesystem::path& path);

/**
 * @brief Read which file or folder an address leads to.
 * @param address Address of a local file or folder.
 * @return Path of it, or an empty path when the address is not a local one.
 */
[[nodiscard]] std::filesystem::path GetPath(const QUrl& address);
