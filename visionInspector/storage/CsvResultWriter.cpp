#include "CsvResultWriter.h"

#include <cerrno>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

#include "AtomicWrite.h"
#include "FileNames.h"
#include "IResultWriter.h"
#include "InspectionItem.h"
#include "InspectionResult.h"
#include "LocalTime.h"
#include "StorageFailure.h"

// The names and the values are those of docs/inspection/spec.md, section 7.
static constexpr std::string_view BYTE_ORDER_MARK{"\xEF\xBB\xBF"};
static constexpr std::string_view COLUMN_NAMES{"number,image,verdict,reason,defect_count,truth,sensitivity,reference\n"};

static std::string_view GetVerdictText(Verdict verdict) noexcept
{
    switch (verdict)
    {
    case Verdict::Ok:
        return "OK";
    case Verdict::Ng:
        return "NG";
    case Verdict::NotJudged:
        return "NOT_JUDGED";
    case Verdict::Unreadable:
        return "UNREADABLE";
    }

    return {};
}

static std::string_view GetReasonText(NotJudgedReason reason) noexcept
{
    switch (reason)
    {
    case NotJudgedReason::NoReference:
        return "NO_REFERENCE";
    case NotJudgedReason::SizeDiffers:
        return "SIZE_DIFFERS";
    case NotJudgedReason::PartNotFound:
        return "PART_NOT_FOUND";
    }

    return {};
}

static std::string_view GetTruthText(Truth truth) noexcept
{
    return truth == Truth::Good ? "good" : "defect";
}

/** @brief Write a value so that all of it stays in one cell. */
static std::string FormatText(const std::string& sValue)
{
    if (sValue.find_first_of(",\"\r\n") == std::string::npos)
    {
        return sValue;
    }

    std::string sQuoted = "\"";
    for (const char c : sValue)
    {
        // Two quotes stand for one inside a value.
        sQuoted.append(c == '"' ? 2 : 1, c);
    }

    return sQuoted + '"';
}

static std::string FormatRow(const ResultRow& row)
{
    return std::format("{},{},{},{},{},{},{},{}\n",
                       row.number,
                       FormatText(row.image.string()),
                       GetVerdictText(row.verdict),
                       row.reason.transform(GetReasonText).value_or(""),
                       row.defectCount,
                       row.truth.transform(GetTruthText).value_or(""),
                       row.iSensitivity,
                       FormatText(row.sReferenceName));
}

static std::string FormatFile(std::span<const ResultRow> rows)
{
    std::string sText{BYTE_ORDER_MARK};
    sText += COLUMN_NAMES;
    for (const ResultRow& row : rows)
    {
        sText += FormatRow(row);
    }

    return sText;
}

/** @brief Take a free name by creating an empty file, or tell why no file can be created in the folder. */
static std::expected<std::filesystem::path, std::string> ReserveFile(const std::filesystem::path& folder, const std::string& sStem)
{
    while (true)
    {
        const std::filesystem::path file = files::FindFreePath(folder, sStem, ".csv");
        const std::ofstream stream{file, std::ios::noreplace};
        if (stream.is_open())
        {
            return file;
        }

        // Another program may have taken the name since it was free, and only then is there a next name to try.
        // A stream does not tell why it failed, but the system call below it does.
        if (errno != EEXIST)
        {
            return std::unexpected{"cannot create " + file.string() + ": " + std::generic_category().message(errno)};
        }
    }
}

/** @brief Write a new file, or tell the cause for the log and leave no file. */
static std::expected<std::filesystem::path, std::string> WriteNewFile(const std::filesystem::path& folder, const std::string& sStem, const std::string& sText)
{
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    if (error)
    {
        return std::unexpected{"cannot create " + folder.string() + ": " + error.message()};
    }

    // Writing replaces a file of the same name, so the name must belong to this file before.
    const std::expected<std::filesystem::path, std::string> file = ReserveFile(folder, sStem);
    if (!file)
    {
        return file;
    }

    if (const std::expected<void, std::string> written = files::WriteTextAtomically(*file, sText); !written)
    {
        std::filesystem::remove(*file, error);
        return std::unexpected{written.error()};
    }

    return file;
}

CCsvResultWriter::CCsvResultWriter(const std::filesystem::path& resultsFolder)
    : m_resultsFolder{resultsFolder}
{
}

std::expected<std::filesystem::path, StorageFailure> CCsvResultWriter::Write(const LocalTime& savedAt, std::span<const ResultRow> rows)
{
    return WriteNewFile(m_resultsFolder, files::FormatTimeName(savedAt), FormatFile(rows)).transform_error([this](const std::string& sCause) {
        return StorageFailure{.folder = m_resultsFolder, .sCause = sCause};
    });
}
