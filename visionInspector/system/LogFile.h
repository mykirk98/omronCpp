#pragma once

#include <filesystem>
#include <memory>

#include <spdlog/async_logger.h> // Declares the thread pool, whose own header does not compile without this one.
#include <spdlog/fwd.h>

struct LocalTime;

/**
 * @brief The log file of one run of the program, written by a thread of its own. Every line is in the file once this object is gone, even when others still hold the logger.
 */
class CLogFile final
{
public:
    /**
     * @param logsFolder Folder of the log files, created when it does not exist; when no file can be created in it, the lines go to the standard error.
     * @param startedAt When the program was started, whose day names the file.
     */
    CLogFile(const std::filesystem::path& logsFolder, const LocalTime& startedAt);
    ~CLogFile() = default;

    CLogFile(const CLogFile&) = delete;
    CLogFile& operator=(const CLogFile&) = delete;
    CLogFile(CLogFile&&) = delete;
    CLogFile& operator=(CLogFile&&) = delete;

    /**
     * @brief Get the logger of this file, which several threads may use at once.
     * @return Logger that keeps errors, warnings and information; to be used only while this object lives.
     */
    [[nodiscard]] std::shared_ptr<spdlog::logger> GetLogger() const noexcept;

    /**
     * @brief Get the path to show to a person.
     * @return Path of the log file, or of the one that could not be created.
     */
    [[nodiscard]] const std::filesystem::path& GetPath() const noexcept;

private:
    std::filesystem::path m_path;
    std::shared_ptr<spdlog::details::thread_pool> m_pLogThread; ///< Held here only, so it writes what waits and ends with this object
    std::shared_ptr<spdlog::logger> m_pLogger;
};
