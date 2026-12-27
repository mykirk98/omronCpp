#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "InspectionResult.h"
#include "LocalTime.h"

/**
 * @brief What a part really is, known from the folder that its image lies in.
 */
enum class Truth
{
    Good,
    Defect
};

/**
 * @brief How a verdict is wrong, as the list shows it.
 */
enum class Mismatch
{
    Missed,    ///< A defective part that is OK or could not be compared with the reference
    FalseAlarm ///< A good part that is NG
};

/**
 * @brief One line of the list of images. Its number is its position in the list plus 1.
 */
struct InspectionItem
{
    std::filesystem::path file;              ///< Full path of the image file
    std::string sName;                       ///< Path from the selected folder on, or the file name of a captured image
    std::optional<Truth> truth;              ///< What the part really is, or nothing when that is not known
    std::optional<LocalTime> capturedAt;     ///< When the image was captured, or nothing for an image of a dataset
    std::optional<CInspectionResult> result; ///< Result of the inspection, or nothing before it
};

/**
 * @brief Compare the verdict of an image with what the part really is.
 * @param item Line of the list.
 * @return How the verdict is wrong, or nothing in every other case, such as without a reference.
 */
[[nodiscard]] std::optional<Mismatch> GetMismatch(const InspectionItem& item) noexcept;

/**
 * @brief Tell whether an image was inspected but its file could not be read.
 * @param item Line of the list.
 */
[[nodiscard]] bool IsUnreadable(const InspectionItem& item) noexcept;
