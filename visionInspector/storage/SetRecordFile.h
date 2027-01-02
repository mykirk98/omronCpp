#pragma once

#include <expected>
#include <filesystem>

#include "ISetRecordWriter.h"
#include "StorageFailure.h"

struct SyncSet;

/**
 * @brief Record of the sets of a folder in its file `sets.csv`, which Excel opens with Korean text intact. A write that fails or is cut short can leave an incomplete last line, which the next set then continues.
 */
class CSetRecordFile final : public ISetRecordWriter
{
public:
    [[nodiscard]] std::expected<void, StorageFailure> Append(const std::filesystem::path& folder, const SyncSet& set) override;
};
