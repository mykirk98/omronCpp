#pragma once

#include <expected>
#include <filesystem>
#include <span>

#include "IResultWriter.h"
#include "StorageFailure.h"

struct LocalTime;

/**
 * @brief Results in CSV files that Excel opens with Korean text intact. A new file never takes the place of another one, even when two programs save at the same time.
 */
class CCsvResultWriter final : public IResultWriter
{
public:
    /**
     * @param resultsFolder Full path of the folder that holds the files, created by the first write.
     */
    explicit CCsvResultWriter(const std::filesystem::path& resultsFolder);

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> Write(const LocalTime& savedAt, std::span<const ResultRow> rows) override;

private:
    std::filesystem::path m_resultsFolder;
};
