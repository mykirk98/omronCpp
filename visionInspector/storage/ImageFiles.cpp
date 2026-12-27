#include "ImageFiles.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <optional>
#include <stop_token>
#include <system_error>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include "IImageFolder.h"

namespace
{
/** @brief What a search through folders has found so far, as paths from the selected folder on. */
struct FoundPaths
{
    std::vector<std::filesystem::path> files;           ///< Files
    std::vector<std::filesystem::path> unlistedFolders; ///< Folders whose own files are not found yet
};
} // namespace

/** @brief Read all bytes of a file into one row, or nothing when it is no file or cannot be read. */
static std::optional<cv::Mat> ReadBytes(const std::filesystem::path& file)
{
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(file, error);
    // OpenCV counts the bytes with an `int`.
    if (error || !std::in_range<int>(size))
    {
        return std::nullopt;
    }

    cv::Mat bytes(1, static_cast<int>(size), CV_8UC1);
    std::ifstream stream{file, std::ios::binary};
    if (!stream.read(bytes.ptr<char>(), static_cast<std::streamsize>(size)))
    {
        return std::nullopt;
    }

    return bytes;
}

/** @brief Tell whether an entry is a folder itself, not a link to one. */
static bool IsFolder(const std::filesystem::directory_entry& entry) noexcept
{
    std::error_code error;
    return !entry.is_symlink(error) && entry.is_directory(error);
}

/** @brief Tell whether an entry is a file or a link to one. */
static bool IsFile(const std::filesystem::directory_entry& entry) noexcept
{
    std::error_code error;
    return entry.is_regular_file(error);
}

/**
 * @brief Add the files and the folders that lie right in a folder.
 * @param folder Full path of the selected folder.
 * @param current Folder to look into, as a path from the selected folder on.
 * @param stopToken Checked at every entry; a stop leaves the rest out.
 * @param found Gets the files and the folders.
 * @return Why the folder could not be read to its end, or no error.
 */
static std::error_code AddEntries(const std::filesystem::path& folder, const std::filesystem::path& current, const std::stop_token& stopToken, FoundPaths& found)
{
    std::error_code error;
    for (std::filesystem::directory_iterator entry{folder / current, error}; entry != std::filesystem::directory_iterator{} && !stopToken.stop_requested(); entry.increment(error))
    {
        const std::filesystem::path name = entry->path().filename();
        if (name.native().starts_with('.'))
        {
            continue;
        }

        if (IsFolder(*entry))
        {
            found.unlistedFolders.push_back(current / name);
        }
        else if (IsFile(*entry))
        {
            found.files.push_back(current / name);
        }
    }

    return error;
}

std::optional<cv::Mat> CImageFiles::Read(const std::filesystem::path& file) const
{
    try
    {
        const std::optional<cv::Mat> bytes = ReadBytes(file);
        if (!bytes)
        {
            return std::nullopt;
        }

        // `cv::imread` would invent the missing part of a JPEG file that lacks its end; from memory it is an error.
        const cv::Mat image = cv::imdecode(*bytes, cv::IMREAD_ANYCOLOR);
        return image.empty() ? std::nullopt : std::optional{image};
    }
    catch (const cv::Exception& error)
    {
        // Too little memory tells nothing about the file, unlike an empty file or an image that claims to be too large.
        if (error.code == cv::Error::StsNoMem)
        {
            throw;
        }

        return std::nullopt;
    }
}

std::expected<FolderFiles, ListFailure> CImageFiles::ListFiles(const std::filesystem::path& folder, std::stop_token stopToken) const
{
    // From the folder on, the empty path is the folder itself.
    FoundPaths found{.files = {}, .unlistedFolders = {std::filesystem::path{}}};
    std::vector<SkippedFolder> skippedFolders;
    while (!found.unlistedFolders.empty() && !stopToken.stop_requested())
    {
        const std::filesystem::path current = std::move(found.unlistedFolders.back());
        found.unlistedFolders.pop_back();
        const std::error_code error = AddEntries(folder, current, stopToken, found);
        if (error && current.empty())
        {
            return std::unexpected{FolderUnreadable{.sCause = error.message()}};
        }

        // A folder below that cannot be read must not cost the files of the others.
        if (error)
        {
            skippedFolders.push_back({.folder = folder / current, .sCause = error.message()});
        }
    }

    // The loops end early after a stop, and an incomplete list must not go out.
    if (stopToken.stop_requested())
    {
        return std::unexpected{ListStopped{}};
    }

    return FolderFiles{.files = std::move(found.files), .skippedFolders = std::move(skippedFolders)};
}
