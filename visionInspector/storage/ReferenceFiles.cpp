#include "ReferenceFiles.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <opencv2/core.hpp>

#include "AtomicWrite.h"
#include "LocalTime.h"
#include "Mode.h"
#include "Reference.h"

// The names and the values are those of docs/inspection/data-model.md, section 3.
static constexpr const char* FORMAT = "format";
static constexpr const char* NAME = "name";
static constexpr const char* CREATED_AT = "created_at";
static constexpr const char* IMAGE_COUNT = "image_count";
static constexpr const char* IMAGE_WIDTH = "image_width";
static constexpr const char* IMAGE_HEIGHT = "image_height";
static constexpr const char* LEVEL = "level";
static constexpr const char* SCALE = "scale";
static constexpr const char* SYMMETRY = "symmetry";
static constexpr const char* SOLID = "solid";
static constexpr const char* OPEN = "open";
static constexpr const char* MEAN = "mean";
static constexpr const char* SPREAD = "spread";
static constexpr const char* LIMITS = "limits";
static constexpr const char* OTHER_SHAPES = "other_shapes";
static constexpr int KNOWN_FORMAT = 1;
// Every gzip file starts with these.
static constexpr std::array GZIP_START{'\x1f', '\x8b'};

/** @brief Put a text in quotes, without which OpenCV would take `true` for a number and drop spaces and quotes at the ends. */
static std::string Quote(const std::string& sText)
{
    std::string sQuoted{'"'};
    for (const char c : sText)
    {
        switch (c)
        {
        case '\n':
            sQuoted += "\\n";
            break;
        case '\r':
            sQuoted += "\\r";
            break;
        case '\t':
            sQuoted += "\\t";
            break;
        case '"':
        case '\\':
            sQuoted += '\\';
            [[fallthrough]];
        default:
            sQuoted += c;
        }
    }
    return sQuoted + '"';
}

static std::string FormatTime(const LocalTime& time)
{
    const int iOffset = std::abs(time.iUtcOffsetMinutes);
    return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}{}{:02}:{:02}", time.iYear, time.iMonth, time.iDay, time.iHour, time.iMinute, time.iSecond, time.iUtcOffsetMinutes < 0 ? '-' : '+', iOffset / 60, iOffset % 60);
}

/** @brief Read a time, or one without a date, which no reference has, from a text that is not exactly as `FormatTime` writes it. */
static LocalTime ParseTime(const std::string& sText)
{
    LocalTime time;
    char cSign = '+';
    int iOffsetHours = 0;
    int iOffsetMinutes = 0;
    // What it cannot read makes the text below a different one.
    (void)std::sscanf(sText.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d%c%2d:%2d", &time.iYear, &time.iMonth, &time.iDay, &time.iHour, &time.iMinute, &time.iSecond, &cSign, &iOffsetHours, &iOffsetMinutes);
    time.iUtcOffsetMinutes = (cSign == '-' ? -1 : 1) * (iOffsetHours * 60 + iOffsetMinutes);
    return FormatTime(time) == sText ? time : LocalTime{};
}

static void WriteValues(cv::FileStorage& file, const ReferenceData& data)
{
    file.write(FORMAT, KNOWN_FORMAT);
    file.write(NAME, Quote(data.sName));
    file.write(CREATED_AT, FormatTime(data.createdAt));
    file.write(IMAGE_COUNT, data.iImageCount);
    file.write(IMAGE_WIDTH, data.iImageWidth);
    file.write(IMAGE_HEIGHT, data.iImageHeight);
    file.write(LEVEL, data.iLevel);
    file.write(SCALE, data.scale);
    file.write(SYMMETRY, data.iSymmetry);
    file.write(SOLID, data.solid);
    file.write(OPEN, data.open);
    file.write(MEAN, data.mean);
    file.write(SPREAD, data.spread);

    file.startWriteStruct(OTHER_SHAPES, cv::FileNode::SEQ);
    for (const cv::Mat& shape : data.otherShapes)
    {
        file.write("", shape);
    }
    file.endWriteStruct();

    // At the end, because OpenCV does not tell that a file is cut off: this list needs its closing bracket, while the one above could just seem shorter.
    file.startWriteStruct(LIMITS, cv::FileNode::SEQ | cv::FileNode::FLOW);
    for (const double limit : data.limits)
    {
        file.write("", limit);
    }
    file.endWriteStruct();
}

/** @brief Read an integer, or -1, which no value may be, where there is none. */
static int ReadInteger(const cv::FileNode& node)
{
    const int64_t number = node.isInt() ? static_cast<int64_t>(node) : -1;
    return std::in_range<int>(number) ? static_cast<int>(number) : -1;
}

/** @brief Read a number, or 0, which no value may be, where there is none. */
static double ReadNumber(const cv::FileNode& node)
{
    return node.isInt() || node.isReal() ? node.real() : 0.0;
}

static std::array<double, 3> ReadLimits(const cv::FileNode& node)
{
    std::array<double, 3> limits{};
    if (node.isSeq() && node.size() == limits.size())
    {
        for (size_t index = 0; index < limits.size(); ++index)
        {
            limits[index] = ReadNumber(node[static_cast<int>(index)]);
        }
    }
    return limits;
}

/** @brief Read a map, or an empty one, which no reference has, where there is none of the right size. */
static cv::Mat ReadMap(const cv::FileNode& node)
{
    // OpenCV would take the memory for any size that the file claims, before it looks for the cells.
    const bool bFits = node.isMap() && ReadInteger(node["rows"]) == MAP_SIZE && ReadInteger(node["cols"]) == MAP_SIZE;
    return bFits ? node.mat() : cv::Mat{};
}

/** @brief Read a list of maps, or a list with an empty map, which no reference has, where there is none. */
static std::vector<cv::Mat> ReadMaps(const cv::FileNode& node)
{
    if (!node.isSeq())
    {
        return std::vector<cv::Mat>(1);
    }

    std::vector<cv::Mat> maps;
    for (const cv::FileNode& map : node)
    {
        maps.push_back(ReadMap(map));
    }
    return maps;
}

/** @brief Read the values, where one that is missing or of another type becomes one that no reference has. */
static ReferenceData ReadValues(const cv::FileStorage& file)
{
    return ReferenceData{.sName = file[NAME].string(),
                         .createdAt = ParseTime(file[CREATED_AT].string()),
                         .iImageCount = ReadInteger(file[IMAGE_COUNT]),
                         .iImageWidth = ReadInteger(file[IMAGE_WIDTH]),
                         .iImageHeight = ReadInteger(file[IMAGE_HEIGHT]),
                         .iLevel = ReadInteger(file[LEVEL]),
                         .scale = ReadNumber(file[SCALE]),
                         .iSymmetry = ReadInteger(file[SYMMETRY]),
                         .solid = ReadMap(file[SOLID]),
                         .open = ReadMap(file[OPEN]),
                         .mean = ReadMap(file[MEAN]),
                         .spread = ReadMap(file[SPREAD]),
                         .limits = ReadLimits(file[LIMITS]),
                         .otherShapes = ReadMaps(file[OTHER_SHAPES])};
}

/** @brief Check a file before OpenCV reads it, which would not tell why it cannot open one, and would take one without the checksum of gzip. */
static std::expected<void, std::string> CheckFile(const std::filesystem::path& path)
{
    std::ifstream stream{path, std::ios::binary};
    if (!stream.is_open())
    {
        return std::unexpected{"cannot open it: " + std::generic_category().message(errno)};
    }

    std::array<char, GZIP_START.size()> start{};
    stream.read(start.data(), start.size());
    if (start != GZIP_START)
    {
        return std::unexpected{"it is not compressed with gzip"};
    }

    return {};
}

/** @brief Read a file, or tell why it does not hold a reference. */
static std::expected<CReference, std::string> Read(const std::filesystem::path& path)
{
    if (const std::expected<void, std::string> checked = CheckFile(path); !checked)
    {
        return std::unexpected{checked.error()};
    }

    ReferenceData data;
    try
    {
        const cv::FileStorage file{path.string(), cv::FileStorage::READ};
        if (ReadInteger(file[FORMAT]) != KNOWN_FORMAT)
        {
            return std::unexpected{std::format("{} is not {}", FORMAT, KNOWN_FORMAT)};
        }
        data = ReadValues(file);
    }
    catch (const cv::Exception& error)
    {
        // Too little memory tells nothing about the file.
        if (error.code == cv::Error::StsNoMem)
        {
            throw;
        }

        return std::unexpected{error.what()};
    }

    return CReference::Create(std::move(data)).transform_error([](const std::string& sName) { return sName + " is missing or not valid"; });
}

static bool IsSameMap(const cv::Mat& map, const cv::Mat& other)
{
    return map.size() == other.size() && map.type() == other.type() && cv::norm(map, other, cv::NORM_INF) == 0.0;
}

/** @brief Tell whether a file would hold the same values for both, with the time as it writes it. */
static bool HaveSameValues(const ReferenceData& data, const ReferenceData& other)
{
    return data.sName == other.sName && FormatTime(data.createdAt) == FormatTime(other.createdAt) && data.iImageCount == other.iImageCount &&
           data.iImageWidth == other.iImageWidth && data.iImageHeight == other.iImageHeight && data.iLevel == other.iLevel &&
           data.scale == other.scale && data.iSymmetry == other.iSymmetry && data.limits == other.limits &&
           IsSameMap(data.solid, other.solid) && IsSameMap(data.open, other.open) && IsSameMap(data.mean, other.mean) && IsSameMap(data.spread, other.spread) &&
           std::ranges::equal(data.otherShapes, other.otherShapes, IsSameMap);
}

/** @brief Write a file and read it again, because OpenCV does not tell when something could not be written, such as on a full disk. */
static std::expected<void, std::string> Write(const std::filesystem::path& path, const ReferenceData& data)
{
    // OpenCV would not tell why it cannot open a file.
    if (const std::ofstream stream{path}; !stream.is_open())
    {
        return std::unexpected{"cannot open the temporary file: " + std::generic_category().message(errno)};
    }

    {
        cv::FileStorage file{path.string(), cv::FileStorage::WRITE | cv::FileStorage::BASE64};
        WriteValues(file, data);
    }

    const std::expected<CReference, std::string> written = Read(path);
    if (!written)
    {
        return std::unexpected{"what was written cannot be read: " + written.error()};
    }

    if (!HaveSameValues(written->GetData(), data))
    {
        return std::unexpected{"what was written has other values"};
    }

    return {};
}

CReferenceFiles::CReferenceFiles(const std::filesystem::path& programFolder)
    : m_folder{programFolder / "references"}
{
}

std::expected<std::optional<CReference>, std::string> CReferenceFiles::Load(Mode mode) const
{
    const std::filesystem::path file = GetFile(mode);
    std::error_code error;
    if (!std::filesystem::exists(file, error) && !error)
    {
        return std::nullopt;
    }

    return Read(file).transform_error([&file](const std::string& sCause) { return "cannot read " + file.string() + ": " + sCause; });
}

std::expected<void, std::string> CReferenceFiles::Save(Mode mode, const CReference& reference)
{
    return files::WriteAtomically(GetFile(mode), [&reference](const std::filesystem::path& temporary) { return Write(temporary, reference.GetData()); });
}

std::filesystem::path CReferenceFiles::GetFile(Mode mode) const
{
    return m_folder / (mode == Mode::Live ? "live.yml.gz" : "dataset.yml.gz");
}
