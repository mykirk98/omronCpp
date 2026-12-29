#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>

#include "ISettingsRepository.h"
#include "Settings.h"

/**
 * @brief The settings in `settings.json`. A file with a value that is not valid, or missing other than the workspace, counts as unreadable as a whole, and stays as it is until the next save.
 */
class CSettingsFile final : public ISettingsRepository
{
public:
    /**
     * @param programFolder Full path of the folder that holds the file, created by the first save.
     */
    explicit CSettingsFile(const std::filesystem::path& programFolder);

    [[nodiscard]] std::expected<std::optional<Settings>, std::string> Load() const override;

    /** @brief Refuse settings that could not be loaded again, such as an image folder without its full path. */
    [[nodiscard]] std::expected<void, std::string> Save(const Settings& settings) override;

private:
    std::filesystem::path m_file;
};
