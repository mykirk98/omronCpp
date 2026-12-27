#include "SettingsFile.h"

#include <cerrno>
#include <expected>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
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

// The names and the values are those of docs/inspection/data-model.md, section 2.
static constexpr QLatin1StringView FORMAT{"format"};
static constexpr QLatin1StringView MODE{"mode"};
static constexpr QLatin1StringView DATASET_FOLDER{"dataset_folder"};
static constexpr QLatin1StringView CAMERA_SERIAL{"camera_serial"};
static constexpr QLatin1StringView SENSITIVITY{"sensitivity"};
static constexpr int KNOWN_FORMAT = 1;

static QLatin1StringView GetModeName(Mode mode) noexcept
{
    return mode == Mode::Live ? QLatin1StringView{"live"} : QLatin1StringView{"dataset"};
}

static QJsonValue MakeTextOrNull(const std::optional<std::string>& text)
{
    return text ? QJsonValue{QString::fromStdString(*text)} : QJsonValue{QJsonValue::Null};
}

static std::string Encode(const Settings& settings)
{
    const std::optional<std::string> folder = settings.datasetFolder.transform([](const std::filesystem::path& path) { return path.string(); });
    const QJsonObject values{{FORMAT, KNOWN_FORMAT},
                             {MODE, GetModeName(settings.mode)},
                             {DATASET_FOLDER, MakeTextOrNull(folder)},
                             {CAMERA_SERIAL, MakeTextOrNull(settings.cameraSerial)},
                             {SENSITIVITY, settings.sensitivity.GetLevel()}};
    return QJsonDocument{values}.toJson().toStdString();
}

static std::string ReadText(const QJsonValue& value)
{
    return value.toString().toStdString();
}

static std::optional<Mode> ReadMode(const QJsonValue& value)
{
    for (const Mode mode : {Mode::Dataset, Mode::Live})
    {
        if (value.toString() == GetModeName(mode))
        {
            return mode;
        }
    }

    return std::nullopt;
}

/** @brief Tell why a value cannot be used, where `sRule` is what it should have been. */
static std::unexpected<std::string> Refuse(const QJsonObject& values, QLatin1StringView name, const std::string& sRule)
{
    return std::unexpected{std::string{name.data()} + (values.contains(name) ? " is not " + sRule : " is missing")};
}

/** @brief Make settings from the values of a file, or tell which value is wrong. */
static std::expected<Settings, std::string> MakeSettings(const QJsonObject& values)
{
    // Anything but an integer reads as 0, which is neither a format nor a sensitivity.
    if (values[FORMAT].toInt() != KNOWN_FORMAT)
    {
        return Refuse(values, FORMAT, std::to_string(KNOWN_FORMAT));
    }

    const std::optional<Mode> mode = ReadMode(values[MODE]);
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

    const std::optional<CSensitivity> sensitivity = CSensitivity::FromLevel(values[SENSITIVITY].toInt());
    if (!sensitivity)
    {
        return Refuse(values, SENSITIVITY, "an integer from " + std::to_string(CSensitivity::LOWEST) + " to " + std::to_string(CSensitivity::HIGHEST));
    }

    return Settings{.mode = *mode,
                    .datasetFolder = folder.isNull() ? std::nullopt : std::optional{folderPath},
                    .cameraSerial = serial.isNull() ? std::nullopt : std::optional{ReadText(serial)},
                    .sensitivity = *sensitivity};
}

static std::expected<Settings, std::string> Decode(const std::string& sText)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(QByteArray::fromStdString(sText), &error);
    if (error.error != QJsonParseError::NoError)
    {
        return std::unexpected{"not JSON: " + error.errorString().toStdString() + " at byte " + std::to_string(error.offset)};
    }

    return MakeSettings(document.object());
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
