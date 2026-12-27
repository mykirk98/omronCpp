#pragma once

#include <expected>
#include <filesystem>
#include <stop_token>
#include <vector>

#include "IImageFolder.h"
#include "InspectionItem.h"

namespace images
{
/**
 * @brief Find the images in a folder and in every folder below it.
 * @param lister Lists the files of the folder.
 * @param folder Full path of the folder.
 * @param stopToken Checked at every file, so that a stop takes less than a second on a local disk.
 * @return Paths from the folder on, in name order, or why the folder could not be searched.
 */
[[nodiscard]] std::expected<std::vector<std::filesystem::path>, ListFailure> Find(const IImageFolder& lister, const std::filesystem::path& folder, std::stop_token stopToken);

/**
 * @brief Make the list of the images that `Find` finds, before any inspection.
 * @param lister Lists the files of the folder.
 * @param folder Full path of the folder.
 * @param stopToken Checked at every file, so that a stop takes less than a second on a local disk.
 * @return One item for each image, in name order, or why the folder could not be searched.
 */
[[nodiscard]] std::expected<std::vector<InspectionItem>, ListFailure> MakeDatasetItems(const IImageFolder& lister, const std::filesystem::path& folder, std::stop_token stopToken);
} // namespace images
