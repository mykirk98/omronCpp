#pragma once

#include <expected>
#include <span>
#include <string>
#include <vector>

#include "CameraPreset.h"

/**
 * @brief Keeps the presets of the cameras after the program ends, for the next start.
 */
class IPresetRepository
{
public:
    virtual ~IPresetRepository() = default;

    IPresetRepository(const IPresetRepository&) = delete;
    IPresetRepository& operator=(const IPresetRepository&) = delete;
    IPresetRepository(IPresetRepository&&) = delete;
    IPresetRepository& operator=(IPresetRepository&&) = delete;

    /**
     * @brief Load every preset.
     * @return The presets, no two with the same model and name and none when none were saved, or the cause for the log when they cannot be read.
     */
    [[nodiscard]] virtual std::expected<std::vector<CCameraPreset>, std::string> Load() const = 0;

    /**
     * @brief Save presets in place of all the ones before, which stay when this fails.
     * @param presets Every preset to keep.
     * @return Nothing, or the cause for the log when they cannot be saved.
     */
    [[nodiscard]] virtual std::expected<void, std::string> Save(std::span<const CCameraPreset> presets) = 0;

protected:
    IPresetRepository() = default;
};
