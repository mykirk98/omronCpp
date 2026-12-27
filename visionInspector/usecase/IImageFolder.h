#pragma once

#include <expected>
#include <filesystem>
#include <stop_token>
#include <vector>

/**
 * @brief Why the files of a folder could not be listed.
 */
enum class ListFailure
{
    Unreadable, ///< The folder does not exist or cannot be read
    Stopped     ///< A stop was requested, which says nothing about the folder
};

/**
 * @brief Finds the files of a folder.
 */
class IImageFolder
{
public:
    virtual ~IImageFolder() = default;

    IImageFolder(const IImageFolder&) = delete;
    IImageFolder& operator=(const IImageFolder&) = delete;
    IImageFolder(IImageFolder&&) = delete;
    IImageFolder& operator=(IImageFolder&&) = delete;

    /**
     * @brief List the files of a folder and of every folder below it, leaving out names that start with a dot.
     * @param folder Full path of the folder.
     * @param stopToken Checked at every file and folder, so that a stop takes less than a second on a local disk.
     * @return Paths from the folder on, in no particular order, or why there are none.
     */
    [[nodiscard]] virtual std::expected<std::vector<std::filesystem::path>, ListFailure> ListFiles(const std::filesystem::path& folder, std::stop_token stopToken) const = 0;

protected:
    IImageFolder() = default;
};
