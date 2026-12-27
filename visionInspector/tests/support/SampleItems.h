#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "InspectionItem.h"
#include "InspectionResult.h"
#include "Summary.h"

/**
 * @brief Make a line of the list for an image in the folder `/images`, which need not exist.
 * @param sName Path of the image from the folder on.
 * @param truth What the part really is, or nothing when that is not known.
 * @param result Result of the inspection, or nothing before it.
 * @return A line without the time of a capture.
 */
[[nodiscard]] InspectionItem MakeItem(const std::string& sName, std::optional<Truth> truth = std::nullopt, std::optional<CInspectionResult> result = std::nullopt);

/**
 * @brief Make a line of the list for a test that does not depend on which image it is.
 * @param truth What the part really is, or nothing when that is not known.
 * @param result Result of the inspection, or nothing before it.
 * @return A line that has the same name as every other one from this function.
 */
[[nodiscard]] InspectionItem MakeItem(std::optional<Truth> truth, std::optional<CInspectionResult> result);

/**
 * @brief Make a line of the list for an image of which only the file is known.
 * @param file Full path of the image.
 * @return A line that is named after the file.
 */
[[nodiscard]] InspectionItem MakeItemFor(const std::filesystem::path& file);

/**
 * @brief Collect the names of all lines, so that a test can compare them at once.
 * @param items Lines of the list.
 * @return A name for each line in their order.
 */
[[nodiscard]] std::vector<std::string> GetNames(const std::vector<InspectionItem>& items);

/**
 * @brief Collect the results of all lines, so that a test can compare them at once.
 * @param items Lines of the list.
 * @return A result for each line in their order, or nothing for a line that has none.
 */
[[nodiscard]] std::vector<std::optional<CInspectionResult>> GetResults(const std::vector<InspectionItem>& items);

/**
 * @brief Sum up a list of images.
 * @param items Lines of the list.
 * @return Counts and rates of these lines.
 */
[[nodiscard]] Summary Summarize(std::span<const InspectionItem> items);
