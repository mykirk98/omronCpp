#pragma once

#include <expected>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ISettingsRepository.h"
#include "Settings.h"

/**
 * @brief A settings file in memory, none at first. Loading gives what was saved last.
 */
class CFakeSettingsRepository final : public ISettingsRepository
{
public:
    /**
     * @brief Set what loading gives until settings are saved.
     * @param result Settings, nothing as if there were no file, or the cause why they cannot be read.
     */
    void SetLoadResult(std::expected<std::optional<Settings>, std::string> result)
    {
        const std::scoped_lock lock{m_mutex};
        m_loadResult = std::move(result);
    }

    /**
     * @brief Set whether saving works from now on.
     * @param result Nothing when it works, or the cause why it does not.
     */
    void SetSaveResult(std::expected<void, std::string> result)
    {
        const std::scoped_lock lock{m_mutex};
        m_saveResult = std::move(result);
    }

    /**
     * @brief Tell which settings the code under test tried to save.
     * @return What every call got, in the order of the calls, with those that failed.
     */
    [[nodiscard]] std::vector<Settings> GetSaves() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_saves;
    }

    [[nodiscard]] std::expected<std::optional<Settings>, std::string> Load() const override
    {
        const std::scoped_lock lock{m_mutex};
        return m_loadResult;
    }

    [[nodiscard]] std::expected<void, std::string> Save(const Settings& settings) override
    {
        const std::scoped_lock lock{m_mutex};
        m_saves.push_back(settings);
        if (m_saveResult)
        {
            m_loadResult = settings;
        }

        return m_saveResult;
    }

private:
    mutable std::mutex m_mutex;
    std::expected<std::optional<Settings>, std::string> m_loadResult;
    std::expected<void, std::string> m_saveResult;
    std::vector<Settings> m_saves;
};
