#include "SettingsKeeper.h"

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

#include "ILogger.h"
#include "ISettingsRepository.h"
#include "LogEvent.h"
#include "Mode.h"
#include "Notice.h"
#include "Sensitivity.h"
#include "Settings.h"
#include "Workspace.h"

CSettingsKeeper::CSettingsKeeper(ISettingsRepository& repository, ILogger& logger)
    : m_repository{repository},
      m_logger{logger}
{
}

bool CSettingsKeeper::Load()
{
    const std::expected<std::optional<Settings>, std::string> loaded = m_repository.Load();
    if (!loaded)
    {
        m_settings = Settings{};
        LogNotice(m_logger, SettingsUnreadable{}, loaded.error());
        return false;
    }

    m_settings = loaded->value_or(Settings{});
    return true;
}

const Settings& CSettingsKeeper::Get() const noexcept
{
    return m_settings;
}

void CSettingsKeeper::SetMode(Mode mode)
{
    Change(m_settings.mode, mode);
}

void CSettingsKeeper::SetDatasetFolder(std::optional<std::filesystem::path> folder)
{
    Change(m_settings.datasetFolder, std::move(folder));
}

void CSettingsKeeper::SetCameraSerial(const std::string& sSerialNumber)
{
    Change(m_settings.cameraSerial, std::optional<std::string>{sSerialNumber});
}

void CSettingsKeeper::SetSensitivity(CSensitivity sensitivity)
{
    Change(m_settings.sensitivity, sensitivity);
}

void CSettingsKeeper::SetWorkspace(Workspace workspace)
{
    Change(m_settings.workspace, workspace);
}

template <typename Value>
void CSettingsKeeper::Change(Value& current, Value value)
{
    if (current == value)
    {
        return;
    }

    current = std::move(value);
    Save();
}

void CSettingsKeeper::Save()
{
    const std::expected<void, std::string> saved = m_repository.Save(m_settings);
    if (!saved)
    {
        LogEvent(m_logger, LogLevel::Warn, "settings_not_saved", {{.key = "cause", .sValue = saved.error()}});
    }
}
