#pragma once

#include <expected>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "CameraPreset.h"
#include "IPresetRepository.h"

/**
 * @brief A preset file in memory, none at first. Loading gives what was saved last.
 */
class CFakePresetRepository final : public IPresetRepository
{
public:
    /**
     * @brief Set what loading gives until presets are saved.
     * @param result Presets, none as if there were no file, or the cause why they cannot be read.
     */
    void SetLoadResult(std::expected<std::vector<CCameraPreset>, std::string> result)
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
     * @brief Tell which presets the code under test tried to save.
     * @return All presets that every call got, in the order of the calls, with those that failed.
     */
    [[nodiscard]] std::vector<std::vector<CCameraPreset>> GetSaves() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_saves;
    }

    [[nodiscard]] std::expected<std::vector<CCameraPreset>, std::string> Load() const override
    {
        const std::scoped_lock lock{m_mutex};
        return m_loadResult;
    }

    [[nodiscard]] std::expected<void, std::string> Save(std::span<const CCameraPreset> presets) override
    {
        const std::scoped_lock lock{m_mutex};
        m_saves.emplace_back(presets.begin(), presets.end());
        if (m_saveResult)
        {
            m_loadResult = m_saves.back();
        }

        return m_saveResult;
    }

private:
    mutable std::mutex m_mutex;
    std::expected<std::vector<CCameraPreset>, std::string> m_loadResult;
    std::expected<void, std::string> m_saveResult;
    std::vector<std::vector<CCameraPreset>> m_saves;
};
