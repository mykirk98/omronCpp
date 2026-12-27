#pragma once

#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "ILogger.h"

/**
 * @brief Logger that collects its lines in memory.
 */
class CFakeLogger final : public ILogger
{
public:
    /**
     * @brief Tell what was logged so far.
     * @return One text for each call, in their order, such as `[warning] settings_not_saved cause=full`.
     */
    [[nodiscard]] std::vector<std::string> GetLines() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_lines;
    }

    void Log(LogLevel level, std::string_view message) noexcept override
    {
        const std::scoped_lock lock{m_mutex};
        m_lines.push_back(std::string{GetPrefix(level)}.append(message));
    }

private:
    [[nodiscard]] static std::string_view GetPrefix(LogLevel level) noexcept
    {
        switch (level)
        {
        case LogLevel::Error:
            return "[error] ";
        case LogLevel::Warn:
            return "[warning] ";
        case LogLevel::Info:
            return "[info] ";
        case LogLevel::Debug:
            return "[debug] ";
        case LogLevel::Trace:
            return "[trace] ";
        }

        return "[unknown] ";
    }

    mutable std::mutex m_mutex;
    std::vector<std::string> m_lines;
};
