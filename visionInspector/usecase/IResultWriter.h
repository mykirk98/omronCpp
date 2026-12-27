#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

#include "InspectionItem.h"
#include "InspectionResult.h"
#include "LocalTime.h"
#include "StorageFailure.h"

/**
 * @brief One line of the result file, with a field for each column.
 */
struct ResultRow
{
    size_t number = 0;                     ///< Number of the image in the list, from 1
    std::filesystem::path image;           ///< Full path of the image file
    Verdict verdict = Verdict::Unreadable; ///< Verdict of the image
    std::optional<NotJudgedReason> reason; ///< Why the image was not judged, or nothing for another verdict
    size_t defectCount = 0;                ///< Number of defect regions
    std::optional<Truth> truth;            ///< What the part really is, or nothing when that is not known
    int iSensitivity = 0;                  ///< Level of the sensitivity that the image was judged with
    std::string sReferenceName;            ///< Name of the reference that the image was judged by, empty without one
};

/**
 * @brief Writes results to a file that a person opens in another program.
 */
class IResultWriter
{
public:
    virtual ~IResultWriter() = default;

    IResultWriter(const IResultWriter&) = delete;
    IResultWriter& operator=(const IResultWriter&) = delete;
    IResultWriter(IResultWriter&&) = delete;
    IResultWriter& operator=(IResultWriter&&) = delete;

    /**
     * @brief Write a new result file without replacing another one.
     * @param savedAt Time that the file is named after.
     * @param rows Lines of the file, in their order.
     * @return Full path of the file, or why it could not be written, in which case no file is left.
     */
    [[nodiscard]] virtual std::expected<std::filesystem::path, StorageFailure> Write(const LocalTime& savedAt, std::span<const ResultRow> rows) = 0;

protected:
    IResultWriter() = default;
};
