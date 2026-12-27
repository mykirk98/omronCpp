#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "InspectionItem.h"
#include "InspectionResult.h"

/**
 * @brief Make a line of the list for an image in the folder `/images`, which need not exist.
 * @param sName Path of the image from the folder on.
 * @param truth What the part really is, or nothing when that is not known.
 * @param result Result of the inspection, or nothing before it.
 * @return A line without the time of a capture.
 */
[[nodiscard]] InspectionItem MakeItem(const std::string& sName, std::optional<Truth> truth = std::nullopt, std::optional<CInspectionResult> result = std::nullopt);

/**
 * @brief Make a line of the list for an image of which only the file is known.
 * @param file Full path of the image.
 * @return A line that is named after the file.
 */
[[nodiscard]] InspectionItem MakeItemFor(const std::filesystem::path& file);

/**
 * @brief Collect the results of all lines, so that a test can compare them at once.
 * @param items Lines of the list.
 * @return A result for each line in their order, or nothing for a line that has none.
 */
[[nodiscard]] std::vector<std::optional<CInspectionResult>> GetResults(const std::vector<InspectionItem>& items);
