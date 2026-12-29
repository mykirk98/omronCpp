#pragma once

#include <expected>
#include <string>
#include <vector>

#include "CameraPreset.h"

class IPresetRepository;

/**
 * @brief Every preset that a person saved, at most one for each name of a model. Only one thread may use an object.
 */
class CPresetShelf final
{
public:
    /**
     * @param repository Keeps the presets for the next start; must outlive this object.
     */
    explicit CPresetShelf(IPresetRepository& repository);

    /**
     * @brief Load the saved presets in place of the ones here.
     * @return Nothing, or the cause when they cannot be read, which leaves no presets here and is logged by the caller.
     */
    [[nodiscard]] std::expected<void, std::string> Load();

    /**
     * @brief Read the presets of every model.
     * @return The presets in no particular order, valid until the next `Load` or `Save`.
     */
    [[nodiscard]] const std::vector<CCameraPreset>& GetAll() const noexcept;

    /**
     * @brief Find the preset with a name among those of a model.
     * @param sModel Model name of the camera.
     * @param sName Name of the preset, without blanks at its ends.
     * @return The preset, valid until the next `Load` or `Save`, or `nullptr` when there is none.
     */
    [[nodiscard]] const CCameraPreset* Find(const std::string& sModel, const std::string& sName) const noexcept;

    /**
     * @brief Save a preset in place of the one with its model and name, or keep all as they were when it cannot be saved.
     * @param preset Preset to save.
     * @return Nothing, or the cause when it cannot be saved, which the caller logs.
     */
    [[nodiscard]] std::expected<void, std::string> Save(CCameraPreset preset);

private:
    IPresetRepository& m_repository;
    std::vector<CCameraPreset> m_presets;
};
