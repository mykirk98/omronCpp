#pragma once

#include <string_view>

/**
 * @brief How much attention a log line needs. The log file keeps `Error`, `Warn` and `Info` only.
 */
enum class LogLevel
{
    Error, ///< An operation failed
    Warn,  ///< Something unexpected happened, and the program went on
    Info,  ///< Something important started, ended or was done
    Debug, ///< Detail for finding a problem
    Trace  ///< Detail of every single step
};

/**
 * @brief Keeps log lines, each with the time of the call. Several threads may use one object at once.
 */
class ILogger
{
public:
    virtual ~ILogger() = default;

    ILogger(const ILogger&) = delete;
    ILogger& operator=(const ILogger&) = delete;
    ILogger(ILogger&&) = delete;
    ILogger& operator=(ILogger&&) = delete;

    /**
     * @brief Log one line without waiting until it is written.
     * @param level How much attention the line needs.
     * @param message Line in the form `event key=value key=value`, which `LogEvent` puts together.
     */
    virtual void Log(LogLevel level, std::string_view message) noexcept = 0;

protected:
    ILogger() = default;
};
