#pragma once

#include <expected>
#include <filesystem>
#include <stop_token>
#include <string>
#include <variant>
#include <vector>

/**
 * @brief The files of a folder were not listed because of a stop, which says nothing about the folder.
 */
struct ListStopped
{
};

/**
 * @brief The files of a folder were not listed because it does not exist or cannot be read.
 */
struct FolderUnreadable
{
    std::string sCause; ///< Reason that the operating system gave, for the log
};

/**
 * @brief Why the files of a folder could not be listed.
 */
using ListFailure = std::variant<ListStopped, FolderUnreadable>;

/**
 * @brief A folder that was left out because it could not be read, or not to its end.
 */
struct SkippedFolder
{
    std::filesystem::path folder; ///< Full path of the folder
    std::string sCause;           ///< Reason that the operating system gave, for the log
};

/**
 * @brief What was found in a folder and in every folder below it.
 */
struct FolderFiles
{
    std::vector<std::filesystem::path> files;  ///< Paths from the folder on
    std::vector<SkippedFolder> skippedFolders; ///< Folders below that could not be read, whose other files are missing in `files`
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
     * @return Files in no particular order and the folders below that could not be read, or why the folder itself could not be listed.
     */
    [[nodiscard]] virtual std::expected<FolderFiles, ListFailure> ListFiles(const std::filesystem::path& folder, std::stop_token stopToken) const = 0;

protected:
    IImageFolder() = default;
};
