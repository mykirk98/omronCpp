#include "SetRecordFile.h"

#include <cerrno>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "CameraDescriptor.h"
#include "CsvText.h"
#include "StorageFailure.h"
#include "SyncSet.h"

// The names and the values are those of docs/camera/spec.md, section 6.5, and docs/camera/data-model.md, section 4.
static constexpr std::string_view COLUMN_NAMES{"set,camera,serial,image,missing,requested_at,clock,camera_time,exposure_ms,gain_db\n"};

static std::string_view GetMissingText(MissingReason reason) noexcept
{
    switch (reason)
    {
    case MissingReason::NotConnected:
        return "NOT_CONNECTED";
    case MissingReason::Inspecting:
        return "INSPECTING";
    case MissingReason::NoImage:
        return "NO_IMAGE";
    case MissingReason::NotSaved:
        return "NOT_SAVED";
    }

    return {};
}

/** @brief Write a value in a format, or nothing when there is none. */
template <typename Value>
static std::string FormatOptional(std::format_string<const Value&> format, const std::optional<Value>& value)
{
    return value ? std::format(format, *value) : std::string{};
}

static std::string FormatRow(const SyncSet& set, const SetShot& shot)
{
    return std::format("{},{},{},{},{},{},{},{},{},{}\n",
                       set.number,
                       csv::FormatCell(GetCameraName(shot.camera)),
                       csv::FormatCell(shot.camera.sSerialNumber),
                       csv::FormatCell(shot.image.string()),
                       shot.missing.transform(GetMissingText).value_or(""),
                       sets::FormatTime(set.requestedAt),
                       FormatOptional("{}", shot.clockNumber),
                       FormatOptional("{}", shot.cameraTimeNs),
                       FormatOptional("{:.3f}", shot.exposureMs),
                       FormatOptional("{:.1f}", shot.gainDb));
}

/** @brief Write the lines of a set, after what every file starts with when the file is new. */
static std::string FormatRows(const SyncSet& set, bool bNewFile)
{
    std::string sText;
    if (bNewFile)
    {
        sText += csv::BYTE_ORDER_MARK;
        sText += COLUMN_NAMES;
    }

    for (const SetShot& shot : set.shots)
    {
        sText += FormatRow(set, shot);
    }

    return sText;
}

/** @brief Add a text to the end of a file, which is created when it does not exist, or tell the cause for the log. */
static std::expected<void, std::string> AppendText(const std::filesystem::path& file, std::string_view text)
{
    std::ofstream stream{file, std::ios::binary | std::ios::app};
    if (!stream.is_open())
    {
        // A stream does not tell why it failed, but the system call below it does.
        return std::unexpected{"cannot open " + file.string() + ": " + std::generic_category().message(errno)};
    }

    stream << text;
    // Closing writes what is still in memory, so a failure may not show before.
    stream.close();
    if (stream.fail())
    {
        return std::unexpected{"cannot write " + file.string() + ": not everything was written: " + std::generic_category().message(errno)};
    }

    return {};
}

std::expected<void, StorageFailure> CSetRecordFile::Append(const std::filesystem::path& folder, const SyncSet& set)
{
    const std::filesystem::path file = folder / "sets.csv";
    std::error_code error;
    const bool bNewFile = !std::filesystem::exists(file, error);
    return AppendText(file, FormatRows(set, bNewFile)).transform_error([&folder](const std::string& sCause) {
        return StorageFailure{.folder = folder, .sCause = sCause};
    });
}
