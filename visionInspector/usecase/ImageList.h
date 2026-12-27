#pragma once

#include <expected>
#include <filesystem>
#include <span>
#include <stop_token>
#include <vector>

#include "IImageFolder.h"
#include "InspectionItem.h"

class ILogger;

namespace images
{
/**
 * @brief The list of the images in a folder, before any inspection.
 */
struct DatasetItems
{
    std::vector<InspectionItem> items;         ///< One item for each image, in name order
    std::vector<SkippedFolder> skippedFolders; ///< Folders below that could not be read, whose other images are missing in `items`
};

/**
 * @brief Find the images in a folder and in every folder below it.
 * @param lister Lists the files of the folder.
 * @param folder Full path of the folder.
 * @param stopToken Checked at every file, so that a stop takes less than a second on a local disk.
 * @return Images in name order and the folders below that could not be read, or why the folder itself could not be searched.
 */
[[nodiscard]] std::expected<FolderFiles, ListFailure> Find(const IImageFolder& lister, const std::filesystem::path& folder, std::stop_token stopToken);

/**
 * @brief Make the list of the images that `Find` finds, before any inspection.
 * @param lister Lists the files of the folder.
 * @param folder Full path of the folder.
 * @param stopToken Checked at every file, so that a stop takes less than a second on a local disk.
 * @return The list and the folders below that could not be read, or why the folder itself could not be searched.
 */
[[nodiscard]] std::expected<DatasetItems, ListFailure> MakeDatasetItems(const IImageFolder& lister, const std::filesystem::path& folder, std::stop_token stopToken);

/**
 * @brief Log one line about the folders that a search skipped, with their number and the first of them, unless there are none.
 * @param logger Logger that gets the line, as a warning.
 * @param skippedFolders Folders that were skipped.
 */
void LogSkippedFolders(ILogger& logger, std::span<const SkippedFolder> skippedFolders);
} // namespace images
