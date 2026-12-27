#include "ImageList.h"

#include <algorithm>
#include <array>
#include <expected>
#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "IImageFolder.h"
#include "ILogger.h"
#include "InspectionItem.h"
#include "LogEvent.h"
#include "NameOrder.h"

static constexpr std::array<std::string_view, 6> IMAGE_EXTENSIONS{".png", ".jpg", ".jpeg", ".bmp", ".tif", ".tiff"};
static constexpr std::string_view GOOD_FOLDER = "good";

/** @brief Orders paths by name. */
struct PathLess
{
    bool operator()(const std::filesystem::path& left, const std::filesystem::path& right) const noexcept
    {
        return names::Less(left.native(), right.native());
    }
};

/** @brief Turn an English capital letter into a small one, whatever the language of the computer. */
static char ToLower(char c) noexcept
{
    return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
}

static bool IsImage(const std::filesystem::path& file)
{
    std::string sExtension = file.extension().string();
    std::ranges::transform(sExtension, sExtension.begin(), ToLower);
    return std::ranges::find(IMAGE_EXTENSIONS, sExtension) != IMAGE_EXTENSIONS.end();
}

/** @brief Tell whether an image lies in the folder of good parts, directly or deeper. */
static bool IsInGoodFolder(const std::filesystem::path& image)
{
    return *image.begin() == GOOD_FOLDER;
}

static std::optional<Truth> FindTruth(const std::filesystem::path& image, bool bGoodFolder)
{
    if (!bGoodFolder || !image.has_parent_path())
    {
        return std::nullopt;
    }

    return IsInGoodFolder(image) ? Truth::Good : Truth::Defect;
}

/** @brief Pick the images out of files and sort them by name; a stop leaves the rest out. */
static std::set<std::filesystem::path, PathLess> SortImages(std::vector<std::filesystem::path> files, const std::stop_token& stopToken)
{
    // Sorted one by one, because sorting all at once could not be stopped and takes seconds for millions of files.
    std::set<std::filesystem::path, PathLess> sorted;
    for (std::filesystem::path& file : files)
    {
        if (stopToken.stop_requested())
        {
            break;
        }

        if (IsImage(file))
        {
            sorted.insert(std::move(file));
        }
    }

    return sorted;
}

std::expected<FolderFiles, ListFailure> images::Find(const IImageFolder& lister, const std::filesystem::path& folder, std::stop_token stopToken)
{
    std::expected<FolderFiles, ListFailure> listed = lister.ListFiles(folder, stopToken);
    if (!listed)
    {
        return listed;
    }

    const std::set<std::filesystem::path, PathLess> sorted = SortImages(std::move(listed->files), stopToken);
    FolderFiles found{.files = {}, .skippedFolders = std::move(listed->skippedFolders)};
    found.files.reserve(sorted.size());
    for (const std::filesystem::path& image : sorted)
    {
        if (stopToken.stop_requested())
        {
            break;
        }

        found.files.push_back(image);
    }

    // The loops end early after a stop, and an incomplete list must not go out.
    if (stopToken.stop_requested())
    {
        return std::unexpected{ListStopped{}};
    }

    return found;
}

std::expected<images::DatasetItems, ListFailure> images::MakeDatasetItems(const IImageFolder& lister, const std::filesystem::path& folder, std::stop_token stopToken)
{
    std::expected<FolderFiles, ListFailure> found = Find(lister, folder, stopToken);
    if (!found)
    {
        return std::unexpected{found.error()};
    }

    const bool bGoodFolder = std::ranges::any_of(found->files, IsInGoodFolder);
    DatasetItems dataset{.items = {}, .skippedFolders = std::move(found->skippedFolders)};
    dataset.items.reserve(found->files.size());
    for (const std::filesystem::path& image : found->files)
    {
        if (stopToken.stop_requested())
        {
            break;
        }

        dataset.items.push_back({.file = folder / image, .sName = image.string(), .truth = FindTruth(image, bGoodFolder), .capturedAt = std::nullopt, .result = std::nullopt});
    }

    // As in `Find`.
    if (stopToken.stop_requested())
    {
        return std::unexpected{ListStopped{}};
    }

    return dataset;
}

void images::LogSkippedFolders(ILogger& logger, std::span<const SkippedFolder> skippedFolders)
{
    if (skippedFolders.empty())
    {
        return;
    }

    const SkippedFolder& first = skippedFolders.front();
    LogEvent(logger, LogLevel::Warn, "folders_skipped",
             {{.key = "skipped_count", .sValue = std::to_string(skippedFolders.size())},
              {.key = "folder", .sValue = first.folder.string()},
              {.key = "cause", .sValue = first.sCause}});
}
