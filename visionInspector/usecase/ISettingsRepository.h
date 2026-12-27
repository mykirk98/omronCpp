#pragma once

#include <expected>
#include <optional>
#include <string>

#include "Settings.h"

/**
 * @brief Keeps the settings after the program ends, for the next start.
 */
class ISettingsRepository
{
public:
    virtual ~ISettingsRepository() = default;

    ISettingsRepository(const ISettingsRepository&) = delete;
    ISettingsRepository& operator=(const ISettingsRepository&) = delete;
    ISettingsRepository(ISettingsRepository&&) = delete;
    ISettingsRepository& operator=(ISettingsRepository&&) = delete;

    /**
     * @brief Load the settings.
     * @return The settings, nothing when none were saved, or the cause for the log when they cannot be read.
     */
    [[nodiscard]] virtual std::expected<std::optional<Settings>, std::string> Load() const = 0;

    /**
     * @brief Save the settings in place of the ones before, which stay when this fails.
     * @param settings Settings to save.
     * @return Nothing, or the cause for the log when they cannot be saved.
     */
    [[nodiscard]] virtual std::expected<void, std::string> Save(const Settings& settings) = 0;

protected:
    ISettingsRepository() = default;
};
