#pragma once

#include <expected>
#include <filesystem>
#include <mutex>
#include <utility>
#include <vector>

#include "ISetRecordWriter.h"
#include "StorageFailure.h"
#include "SyncSet.h"

/**
 * @brief What one call of `CFakeSetRecordWriter::Append` got.
 */
struct RecordedSet
{
    std::filesystem::path folder; ///< Folder of the record
    SyncSet set;                  ///< Set to add to it
};

/**
 * @brief Records of sets in memory. Writing works at first. One thread may read them while another writes.
 */
class CFakeSetRecordWriter final : public ISetRecordWriter
{
public:
    /**
     * @brief Set whether adding a set works from now on.
     * @param result Nothing when it works, or why it does not.
     */
    void SetAppendResult(std::expected<void, StorageFailure> result)
    {
        const std::scoped_lock lock{m_mutex};
        m_appendResult = std::move(result);
    }

    /**
     * @brief Tell which sets the code under test tried to add.
     * @return What every call got, in the order of the calls, with those that failed.
     */
    [[nodiscard]] std::vector<RecordedSet> GetAppends() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_appends;
    }

    [[nodiscard]] std::expected<void, StorageFailure> Append(const std::filesystem::path& folder, const SyncSet& set) override
    {
        const std::scoped_lock lock{m_mutex};
        m_appends.push_back({.folder = folder, .set = set});
        return m_appendResult;
    }

private:
    mutable std::mutex m_mutex;
    std::expected<void, StorageFailure> m_appendResult;
    std::vector<RecordedSet> m_appends;
};
