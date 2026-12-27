#include "LogFile.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <spdlog/async_logger.h>
#include <spdlog/common.h>
#include <spdlog/details/thread_pool.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/sink.h>
#include <spdlog/sinks/stdout_sinks.h>

#include "ILogger.h"
#include "LocalTime.h"
#include "LogEvent.h"
#include "SpdLogger.h"

// The names and the lines are those of docs/inspection/data-model.md, section 4.
static constexpr std::string_view EXTENSION = ".log";
static constexpr const char* LINE_PATTERN = "[%Y-%m-%d %H:%M:%S.%e] [%l] %v";
static constexpr size_t QUEUED_LINES = 8192;

namespace
{
/**
 * @brief Where the lines of this run go.
 */
struct LogTarget
{
    std::filesystem::path path;                 ///< The log file, or the one that could not be created
    std::shared_ptr<spdlog::sinks::sink> pSink; ///< Writes to the file, or to the standard error
    std::optional<std::string> failure;         ///< Why the file could not be created
};
} // namespace

/** @brief Write what the names of all log files of a day begin with. */
static std::string FormatDay(const LocalTime& time)
{
    return std::format("{:04}-{:02}-{:02}-", time.iYear, time.iMonth, time.iDay);
}

static std::filesystem::path MakePath(const std::filesystem::path& folder, const std::string& sDay, unsigned int uNumber)
{
    return folder / std::format("{}{:02}{}", sDay, uNumber, EXTENSION);
}

/** @brief Read the number of a log file, or 0 when the name is not one of that day. */
static unsigned int ReadNumber(const std::filesystem::path& file, const std::string& sDay)
{
    const std::string sStem = file.stem().string();
    if (file.extension() != EXTENSION || !sStem.starts_with(sDay))
    {
        return 0;
    }

    unsigned int uNumber = 0; // Stays 0 without digits, and with more of them than fit.
    const char* const pEnd = sStem.data() + sStem.size();
    const bool bAllRead = std::from_chars(sStem.data() + sDay.size(), pEnd, uNumber).ptr == pEnd;
    // No number comes after the largest one, so a file with it is not from this program.
    return bAllRead && uNumber != std::numeric_limits<unsigned int>::max() ? uNumber : 0;
}

static unsigned int FindLargestNumber(const std::filesystem::path& folder, const std::string& sDay)
{
    unsigned int uLargest = 0;
    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator{folder})
    {
        uLargest = std::max(uLargest, ReadNumber(entry.path(), sDay));
    }

    return uLargest;
}

/** @brief Create a file, unless there is one already. */
static bool TryCreate(const std::filesystem::path& file)
{
    const std::ofstream stream{file, std::ios::out | std::ios::noreplace};
    if (stream.is_open())
    {
        return true;
    }

    // A stream does not tell why it failed, but the system call below it does.
    const std::error_code error{errno, std::generic_category()};
    if (error == std::errc::file_exists)
    {
        return false;
    }

    throw std::filesystem::filesystem_error{"cannot create the log file", file, error};
}

static LogTarget OpenTarget(const std::filesystem::path& folder, const std::string& sDay)
{
    unsigned int uNumber = 1;
    std::filesystem::path path = MakePath(folder, sDay, uNumber);
    try
    {
        std::filesystem::create_directories(folder);
        uNumber = FindLargestNumber(folder, sDay) + 1;
        path = MakePath(folder, sDay, uNumber);
        // Another program may take the number first, and creating the file is what decides whose it is.
        while (!TryCreate(path))
        {
            path = MakePath(folder, sDay, ++uNumber);
        }

        auto pSink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path.string());
        return {.path = std::move(path), .pSink = std::move(pSink), .failure = std::nullopt};
    }
    catch (const std::exception& error)
    {
        return {.path = std::move(path), .pSink = std::make_shared<spdlog::sinks::stderr_sink_mt>(), .failure = error.what()};
    }
}

CLogFile::CLogFile(const std::filesystem::path& logsFolder, const LocalTime& startedAt)
    : m_pLogThread{std::make_shared<spdlog::details::thread_pool>(QUEUED_LINES, 1)}
{
    LogTarget target = OpenTarget(logsFolder, FormatDay(startedAt));
    m_path = std::move(target.path);
    m_pLogger = std::make_shared<spdlog::async_logger>("VisionInspector", std::move(target.pSink), m_pLogThread, spdlog::async_overflow_policy::block);
    m_pLogger->set_pattern(LINE_PATTERN);
    m_pLogger->set_level(spdlog::level::info);
    m_pLogger->flush_on(spdlog::level::info);
    if (target.failure)
    {
        CSpdLogger logger{m_pLogger};
        LogEvent(logger, LogLevel::Warn, "log_file_not_created", {{"cause", *target.failure}});
    }
}

std::shared_ptr<spdlog::logger> CLogFile::GetLogger() const noexcept
{
    return m_pLogger;
}

const std::filesystem::path& CLogFile::GetPath() const noexcept
{
    return m_path;
}
