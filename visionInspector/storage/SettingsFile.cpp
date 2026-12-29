#include "SettingsFile.h"

#include <cerrno>
#include <expected>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLatin1StringView>
#include <QString>

#include "AtomicWrite.h"
#include "Mode.h"
#include "Sensitivity.h"
#include "Settings.h"
#include "Workspace.h"

// The names and the values are those of docs/inspection/data-model.md, section 2.
static constexpr QLatin1StringView FORMAT{"format"};
static constexpr QLatin1StringView WORKSPACE{"workspace"};
static constexpr QLatin1StringView MODE{"mode"};
static constexpr QLatin1StringView DATASET_FOLDER{"dataset_folder"};
static constexpr QLatin1StringView CAMERA_SERIAL{"camera_serial"};
static constexpr QLatin1StringView SENSITIVITY{"sensitivity"};
static constexpr int KNOWN_FORMAT = 1;

static QJsonValue MakeTextOrNull(const std::optional<std::string>& text)
{
    return text ? QJsonValue{QString::fromStdString(*text)} : QJsonValue{QJsonValue::Null};
}

static std::string Encode(const Settings& settings)
{
    const std::optional<std::string> folder = settings.datasetFolder.transform([](const std::filesystem::path& path) { return path.string(); });
    const QJsonObject values{{FORMAT, KNOWN_FORMAT},
                             {WORKSPACE, QString::fromUtf8(GetWorkspaceName(settings.workspace))},
                             {MODE, QString::fromUtf8(GetModeName(settings.mode))},
                             {DATASET_FOLDER, MakeTextOrNull(folder)},
                             {CAMERA_SERIAL, MakeTextOrNull(settings.cameraSerial)},
                             {SENSITIVITY, settings.sensitivity.GetLevel()}};
    return QJsonDocument{values}.toJson().toStdString();
}

static std::string ReadText(const QJsonValue& value)
{
    return value.toString().toStdString();
}

/** @brief Find the choice that a value names, or nothing when it names none of them. */
template <typename Choice>
static std::optional<Choice> ReadChoice(const QJsonValue& value, std::initializer_list<Choice> choices, std::string_view (*fnGetName)(Choice) noexcept)
{
    const std::string sName = ReadText(value);
    for (const Choice choice : choices)
    {
        if (sName == fnGetName(choice))
        {
            return choice;
        }
    }

    return std::nullopt;
}

/** @brief Read the workspace, or nothing when it is none that the program knows. */
static std::optional<Workspace> ReadWorkspace(const QJsonObject& values)
{
    // A file from before there were workspaces has no such value and stays readable.
    if (!values.contains(WORKSPACE))
    {
        return Workspace::Inspect;
    }

    return ReadChoice(values[WORKSPACE], {Workspace::Inspect, Workspace::Camera}, GetWorkspaceName);
}

/** @brief Tell why a value cannot be used, where `sRule` is what it should have been. */
static std::unexpected<std::string> Refuse(const QJsonObject& values, QLatin1StringView name, const std::string& sRule)
{
    return std::unexpected{std::string{name.data()} + (values.contains(name) ? " is not " + sRule : " is missing")};
}

/** @brief Make settings from the values of a file in the known format, or tell which value is wrong. */
static std::expected<Settings, std::string> MakeSettings(const QJsonObject& values)
{
    const std::optional<Workspace> workspace = ReadWorkspace(values);
    if (!workspace)
    {
        return Refuse(values, WORKSPACE, "inspect or camera");
    }

    const std::optional<Mode> mode = ReadChoice(values[MODE], {Mode::Dataset, Mode::Live}, GetModeName);
    if (!mode)
    {
        return Refuse(values, MODE, "dataset or live");
    }

    // Anything but a text reads as an empty path, which is not a full one.
    const QJsonValue folder = values[DATASET_FOLDER];
    const std::filesystem::path folderPath{ReadText(folder)};
    if (!folder.isNull() && !folderPath.is_absolute())
    {
        return Refuse(values, DATASET_FOLDER, "a full path or null");
    }

    const QJsonValue serial = values[CAMERA_SERIAL];
    if (!serial.isNull() && !serial.isString())
    {
        return Refuse(values, CAMERA_SERIAL, "a text or null");
    }

    // Anything but an integer reads as 0, which is not a sensitivity.
    const std::optional<CSensitivity> sensitivity = CSensitivity::FromLevel(values[SENSITIVITY].toInt());
    if (!sensitivity)
    {
        return Refuse(values, SENSITIVITY, "an integer from " + std::to_string(CSensitivity::LOWEST) + " to " + std::to_string(CSensitivity::HIGHEST));
    }

    return Settings{.mode = *mode,
                    .datasetFolder = folder.isNull() ? std::nullopt : std::optional{folderPath},
                    .cameraSerial = serial.isNull() ? std::nullopt : std::optional{ReadText(serial)},
                    .sensitivity = *sensitivity,
                    .workspace = *workspace};
}

static std::expected<Settings, std::string> Decode(const std::string& sText)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(QByteArray::fromStdString(sText), &error);
    if (error.error != QJsonParseError::NoError)
    {
        return std::unexpected{"not JSON: " + error.errorString().toStdString() + " at byte " + std::to_string(error.offset)};
    }

    // Anything but an integer reads as 0, which is not a format.
    const QJsonObject values = document.object();
    if (values[FORMAT].toInt() != KNOWN_FORMAT)
    {
        return Refuse(values, FORMAT, std::to_string(KNOWN_FORMAT));
    }

    return MakeSettings(values);
}

CSettingsFile::CSettingsFile(const std::filesystem::path& programFolder)
    : m_file{programFolder / "settings.json"}
{
}

std::expected<std::optional<Settings>, std::string> CSettingsFile::Load() const
{
    std::error_code error;
    if (!std::filesystem::exists(m_file, error) && !error)
    {
        return std::nullopt;
    }

    const std::ifstream stream{m_file, std::ios::binary};
    if (!stream.is_open())
    {
        const std::string sReason = std::generic_category().message(errno);
        return std::unexpected{"cannot open " + m_file.string() + ": " + sReason};
    }

    std::ostringstream text;
    // Fails when not a single character comes, such as from an empty file or a folder.
    text << stream.rdbuf();
    if (text.fail())
    {
        return std::unexpected{"nothing to read in " + m_file.string()};
    }

    return Decode(text.str());
}

std::expected<void, std::string> CSettingsFile::Save(const Settings& settings)
{
    const std::string sText = Encode(settings);
    // A file that cannot be loaded would lose the other settings too.
    if (const std::expected<Settings, std::string> loadable = Decode(sText); !loadable)
    {
        return std::unexpected{loadable.error()};
    }

    return files::WriteTextAtomically(m_file, sText);
}
