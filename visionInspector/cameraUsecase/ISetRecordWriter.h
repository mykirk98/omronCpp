#pragma once

#include <expected>
#include <filesystem>

#include "StorageFailure.h"

struct SyncSet;

/**
 * @brief Keeps a record of the sets next to their images, which a person opens in another program.
 */
class ISetRecordWriter
{
public:
    virtual ~ISetRecordWriter() = default;

    ISetRecordWriter(const ISetRecordWriter&) = delete;
    ISetRecordWriter& operator=(const ISetRecordWriter&) = delete;
    ISetRecordWriter(ISetRecordWriter&&) = delete;
    ISetRecordWriter& operator=(ISetRecordWriter&&) = delete;

    /**
     * @brief Add one line for each camera of a set to the end of the record of a folder, which starts with the names of the columns.
     * @param folder Full path of the folder that the sets are saved in, which must exist.
     * @param set Set to add, with a line also for a camera that has no image.
     * @return Nothing, or why not all lines could be written; the lines of the sets before are as they were either way.
     */
    [[nodiscard]] virtual std::expected<void, StorageFailure> Append(const std::filesystem::path& folder, const SyncSet& set) = 0;

protected:
    ISetRecordWriter() = default;
};
