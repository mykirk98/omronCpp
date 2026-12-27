#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>

#include "IReferenceRepository.h"
#include "Mode.h"
#include "Reference.h"

/**
 * @brief The references in the folder `references`, in a file for each mode. A file with a value that is missing or not valid counts as unreadable as a whole, and stays as it is until the next save.
 */
class CReferenceFiles final : public IReferenceRepository
{
public:
    /**
     * @param programFolder Full path of the folder that holds `references`, both created by the first save.
     */
    explicit CReferenceFiles(const std::filesystem::path& programFolder);

    [[nodiscard]] std::expected<std::optional<CReference>, std::string> Load(Mode mode) const override;

    /** @brief Refuse a name that would not be the same when it is loaded, such as one with a control character or of thousands of letters. */
    [[nodiscard]] std::expected<void, std::string> Save(Mode mode, const CReference& reference) override;

private:
    [[nodiscard]] std::filesystem::path GetFile(Mode mode) const;

    std::filesystem::path m_folder;
};
