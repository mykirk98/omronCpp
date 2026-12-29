#include "PresetShelf.h"

#include <algorithm>
#include <expected>
#include <string>
#include <utility>
#include <vector>

#include "CameraPreset.h"
#include "IPresetRepository.h"

/** @brief Tell whether a preset is the one with this name among those of this model. */
static bool IsPresetOf(const CCameraPreset& preset, const std::string& sModel, const std::string& sName) noexcept
{
    const PresetData& data = preset.GetData();
    return data.sModel == sModel && data.sName == sName;
}

CPresetShelf::CPresetShelf(IPresetRepository& repository)
    : m_repository{repository}
{
}

std::expected<void, std::string> CPresetShelf::Load()
{
    m_presets.clear();
    std::expected<std::vector<CCameraPreset>, std::string> loaded = m_repository.Load();
    if (!loaded)
    {
        return std::unexpected{std::move(loaded.error())};
    }

    m_presets = std::move(*loaded);
    return {};
}

const std::vector<CCameraPreset>& CPresetShelf::GetAll() const noexcept
{
    return m_presets;
}

const CCameraPreset* CPresetShelf::Find(const std::string& sModel, const std::string& sName) const noexcept
{
    const auto found = std::ranges::find_if(m_presets, [&sModel, &sName](const CCameraPreset& preset) { return IsPresetOf(preset, sModel, sName); });
    return found == m_presets.end() ? nullptr : &*found;
}

std::expected<void, std::string> CPresetShelf::Save(CCameraPreset preset)
{
    const PresetData& data = preset.GetData();
    std::vector<CCameraPreset> presets = m_presets;
    std::erase_if(presets, [&data](const CCameraPreset& other) { return IsPresetOf(other, data.sModel, data.sName); });
    presets.push_back(std::move(preset));

    std::expected<void, std::string> saved = m_repository.Save(presets);
    if (saved)
    {
        m_presets = std::move(presets);
    }

    return saved;
}
