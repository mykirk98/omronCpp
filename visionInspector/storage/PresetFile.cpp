#include "PresetFile.h"

#include <algorithm>
#include <expected>
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLatin1StringView>
#include <QString>
#include <QStringView>
#include <QTime>
#include <QTimeZone>

#include "AtomicWrite.h"
#include "CameraPreset.h"
#include "LocalTime.h"

// The names and the values are those of docs/camera/data-model.md, section 3.
static constexpr QLatin1StringView FORMAT{"format"};
static constexpr QLatin1StringView PRESETS{"presets"};
static constexpr QLatin1StringView MODEL{"model"};
static constexpr QLatin1StringView NAME{"name"};
static constexpr QLatin1StringView EXPOSURE_MS{"exposure_ms"};
static constexpr QLatin1StringView GAIN_DB{"gain_db"};
static constexpr QLatin1StringView FRAMES_PER_SECOND{"frames_per_second"};
static constexpr QLatin1StringView BALANCE_RED{"balance_red"};
static constexpr QLatin1StringView BALANCE_BLUE{"balance_blue"};
static constexpr QLatin1StringView SAVED_AT{"saved_at"};
static constexpr int KNOWN_FORMAT = 1;
// ISO 8601 with the offset from UTC.
static constexpr QStringView TIME_FORMAT{u"yyyy-MM-dd'T'HH:mm:ssttt"};
static constexpr int SECONDS_PER_MINUTE = 60;

static QString EncodeTime(const LocalTime& time)
{
    return QDateTime{QDate{time.iYear, time.iMonth, time.iDay}, QTime{time.iHour, time.iMinute, time.iSecond}, QTimeZone::fromSecondsAheadOfUtc(time.iUtcOffsetMinutes * SECONDS_PER_MINUTE)}.toString(TIME_FORMAT);
}

static QJsonObject EncodePreset(const PresetData& data)
{
    return {{MODEL, QString::fromStdString(data.sModel)},
            {NAME, QString::fromStdString(data.sName)},
            {EXPOSURE_MS, data.exposureMs},
            {GAIN_DB, data.gainDb},
            {FRAMES_PER_SECOND, data.iFramesPerSecond},
            {BALANCE_RED, data.balance ? QJsonValue{data.balance->red} : QJsonValue{QJsonValue::Null}},
            {BALANCE_BLUE, data.balance ? QJsonValue{data.balance->blue} : QJsonValue{QJsonValue::Null}},
            {SAVED_AT, EncodeTime(data.savedAt)}};
}

static QByteArray Encode(std::span<const CCameraPreset> presets)
{
    QJsonArray list;
    for (const CCameraPreset& preset : presets)
    {
        list.append(EncodePreset(preset.GetData()));
    }
    return QJsonDocument{QJsonObject{{FORMAT, KNOWN_FORMAT}, {PRESETS, list}}}.toJson();
}

/** @brief Read a time, or nothing when the text is not exactly as `EncodeTime` writes it. */
static std::optional<LocalTime> DecodeTime(const QString& text)
{
    const QDateTime time = QDateTime::fromString(text, TIME_FORMAT);
    // Qt also takes offsets that are none, such as +09:60.
    if (!time.isValid() || time.toString(TIME_FORMAT) != text)
    {
        return std::nullopt;
    }

    const QDate date = time.date();
    const QTime clock = time.time();
    return LocalTime{.iYear = date.year(), .iMonth = date.month(), .iDay = date.day(), .iHour = clock.hour(), .iMinute = clock.minute(), .iSecond = clock.second(), .iUtcOffsetMinutes = time.offsetFromUtc() / SECONDS_PER_MINUTE};
}

/** @brief Read a number, or one that no preset may have where there is none, because 0 would pass for a gain. */
static double DecodeNumber(const QJsonValue& value)
{
    return value.toDouble(std::numeric_limits<double>::quiet_NaN());
}

/** @brief Read the white balance, or nothing when both values say that the camera has none. */
static std::optional<PresetBalance> DecodeBalance(const QJsonValue& red, const QJsonValue& blue)
{
    if (red.isNull() && blue.isNull())
    {
        return std::nullopt;
    }

    return PresetBalance{.red = DecodeNumber(red), .blue = DecodeNumber(blue)};
}

/** @brief Make a preset from the values of a file, or tell the name of a wrong one. */
static std::expected<CCameraPreset, std::string> DecodePreset(const QJsonObject& values)
{
    const std::optional<LocalTime> savedAt = DecodeTime(values[SAVED_AT].toString());
    if (!savedAt)
    {
        return std::unexpected{std::string{SAVED_AT.data()}};
    }

    // A value that is missing or of another type becomes one that no preset may have.
    return CCameraPreset::Create({.sModel = values[MODEL].toString().toStdString(),
                                  .sName = values[NAME].toString().toStdString(),
                                  .exposureMs = DecodeNumber(values[EXPOSURE_MS]),
                                  .gainDb = DecodeNumber(values[GAIN_DB]),
                                  .iFramesPerSecond = values[FRAMES_PER_SECOND].toInt(),
                                  .balance = DecodeBalance(values[BALANCE_RED], values[BALANCE_BLUE]),
                                  .savedAt = *savedAt});
}

static bool HaveSameModelAndName(const PresetData& data, const PresetData& other) noexcept
{
    return data.sModel == other.sModel && data.sName == other.sName;
}

static std::expected<std::vector<CCameraPreset>, std::string> DecodePresets(const QJsonArray& list)
{
    std::vector<CCameraPreset> presets;
    for (const QJsonValueConstRef value : list)
    {
        const std::string sPreset = "preset " + std::to_string(presets.size() + 1);
        std::expected<CCameraPreset, std::string> preset = DecodePreset(value.toObject());
        if (!preset)
        {
            return std::unexpected{preset.error() + " of " + sPreset + " is missing or not valid"};
        }

        if (std::ranges::any_of(presets, [&preset](const CCameraPreset& other) { return HaveSameModelAndName(preset->GetData(), other.GetData()); }))
        {
            return std::unexpected{sPreset + " has the model and the name of another one"};
        }

        presets.push_back(std::move(*preset));
    }
    return presets;
}

static std::expected<std::vector<CCameraPreset>, std::string> Decode(const QByteArray& text)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(text, &error);
    if (error.error != QJsonParseError::NoError)
    {
        return std::unexpected{"not JSON: " + error.errorString().toStdString() + " at byte " + std::to_string(error.offset)};
    }

    // Anything but an integer reads as 0, which is not a format.
    const QJsonObject values = document.object();
    if (values[FORMAT].toInt() != KNOWN_FORMAT)
    {
        return std::unexpected{"format is missing or not " + std::to_string(KNOWN_FORMAT)};
    }

    const QJsonValue list = values[PRESETS];
    if (!list.isArray())
    {
        return std::unexpected{"presets is missing or not a list"};
    }

    return DecodePresets(list.toArray());
}

/** @brief Get the values of a preset as the file keeps them, with the time in whole seconds. */
static PresetData GetSavedValues(const CCameraPreset& preset)
{
    PresetData data = preset.GetData();
    data.savedAt.iMillisecond = 0;
    return data;
}

CPresetFile::CPresetFile(const std::filesystem::path& programFolder)
    : m_file{programFolder / "camera-presets.json"}
{
}

std::expected<std::vector<CCameraPreset>, std::string> CPresetFile::Load() const
{
    std::error_code error;
    if (!std::filesystem::exists(m_file, error) && !error)
    {
        return {};
    }

    QFile file{m_file};
    if (!file.open(QIODevice::ReadOnly))
    {
        return std::unexpected{"cannot open " + m_file.string() + ": " + file.errorString().toStdString()};
    }

    // When reading stops early, what came is not whole JSON.
    return Decode(file.readAll());
}

std::expected<void, std::string> CPresetFile::Save(std::span<const CCameraPreset> presets)
{
    const QByteArray text = Encode(presets);
    // A file that cannot be loaded would lose the other presets too.
    const std::expected<std::vector<CCameraPreset>, std::string> loadable = Decode(text);
    if (!loadable)
    {
        return std::unexpected{loadable.error()};
    }

    if (!std::ranges::equal(*loadable, presets, {}, &CCameraPreset::GetData, GetSavedValues))
    {
        return std::unexpected{"the presets would not be the same when they are loaded"};
    }

    return files::WriteTextAtomically(m_file, text.toStdString());
}
