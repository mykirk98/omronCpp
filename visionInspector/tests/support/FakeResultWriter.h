#pragma once

#include <expected>
#include <filesystem>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

#include "IResultWriter.h"
#include "LocalTime.h"
#include "StorageFailure.h"

/**
 * @brief What one call of `CFakeResultWriter::Write` got.
 */
struct WrittenResults
{
    LocalTime savedAt;           ///< Time to name the file after
    std::vector<ResultRow> rows; ///< Lines of the file
};

/**
 * @brief Result files in memory. Writing works at first and gives a made-up path.
 */
class CFakeResultWriter final : public IResultWriter
{
public:
    /**
     * @brief Set what writing gives from now on.
     * @param result Full path of the file, or why it could not be written.
     */
    void SetWriteResult(std::expected<std::filesystem::path, StorageFailure> result)
    {
        const std::scoped_lock lock{m_mutex};
        m_writeResult = std::move(result);
    }

    /**
     * @brief Tell which results the code under test tried to write.
     * @return What every call got, in the order of the calls, with those that failed.
     */
    [[nodiscard]] std::vector<WrittenResults> GetWrites() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_writes;
    }

    [[nodiscard]] std::expected<std::filesystem::path, StorageFailure> Write(const LocalTime& savedAt, std::span<const ResultRow> rows) override
    {
        const std::scoped_lock lock{m_mutex};
        m_writes.push_back({.savedAt = savedAt, .rows = {rows.begin(), rows.end()}});
        return m_writeResult;
    }

private:
    mutable std::mutex m_mutex;
    std::expected<std::filesystem::path, StorageFailure> m_writeResult{"/results/results.csv"};
    std::vector<WrittenResults> m_writes;
};
