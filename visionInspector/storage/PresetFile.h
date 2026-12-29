#pragma once

#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "CameraPreset.h"
#include "IPresetRepository.h"

/**
 * @brief The presets in `camera-presets.json`. A file with a preset that is not valid, or that is there twice, counts as unreadable as a whole, and stays as it is until the next save.
 */
class CPresetFile final : public IPresetRepository
{
public:
    /**
     * @param programFolder Full path of the folder that holds the file, created by the first save.
     */
    explicit CPresetFile(const std::filesystem::path& programFolder);

    [[nodiscard]] std::expected<std::vector<CCameraPreset>, std::string> Load() const override;

    /** @brief Refuse presets that the next start would not load the same, such as one whose name starts with a byte order mark. */
    [[nodiscard]] std::expected<void, std::string> Save(std::span<const CCameraPreset> presets) override;

private:
    std::filesystem::path m_file;
};
