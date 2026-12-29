#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "Mode.h"
#include "Sensitivity.h"
#include "Settings.h"
#include "Workspace.h"

class ILogger;
class ISettingsRepository;

/**
 * @brief The settings as they are now, saved at every change. A change stays in effect even when it cannot be saved.
 */
class CSettingsKeeper final
{
public:
    /**
     * @param repository Keeps the settings for the next start; must outlive this object.
     * @param logger Receives the problems with loading and saving; must outlive this object.
     */
    CSettingsKeeper(ISettingsRepository& repository, ILogger& logger);

    /**
     * @brief Load the saved settings, or those of the very first start when there are none to read.
     * @return `false` when settings were saved but cannot be read, which is logged here and left to the caller to tell a person.
     */
    [[nodiscard]] bool Load();

    /**
     * @brief Read the settings.
     * @return The settings with every change so far, saved or not.
     */
    [[nodiscard]] const Settings& Get() const noexcept;

    /**
     * @brief Change the mode, now and for the next start.
     * @param mode Mode that is used from now on.
     */
    void SetMode(Mode mode);

    /**
     * @brief Change the image folder of the dataset mode, now and for the next start.
     * @param folder Full path of the folder, or nothing when none is selected.
     */
    void SetDatasetFolder(std::optional<std::filesystem::path> folder);

    /**
     * @brief Change the camera that a person used last, which is not one that the program selected by itself.
     * @param sSerialNumber Serial number of the camera.
     */
    void SetCameraSerial(const std::string& sSerialNumber);

    /**
     * @brief Change the sensitivity of both modes, now and for the next start.
     * @param sensitivity Sensitivity that is used from now on.
     */
    void SetSensitivity(CSensitivity sensitivity);

    /**
     * @brief Change the workspace, now and for the next start.
     * @param workspace Workspace that the window shows from now on.
     */
    void SetWorkspace(Workspace workspace);

private:
    /** @brief Give one of the settings a new value, and save them all when it differs from the current one. */
    template <typename Value>
    void Change(Value& current, Value value);

    /** @brief Save the settings, or log why they cannot be saved. */
    void Save();

    ISettingsRepository& m_repository;
    ILogger& m_logger;
    Settings m_settings;
};
