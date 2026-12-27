#include "SpdLogger.h"

#include <memory>
#include <string_view>
#include <utility>

#include <spdlog/common.h>
#include <spdlog/logger.h>

#include "ILogger.h"

static spdlog::level::level_enum GetSpdlogLevel(LogLevel level) noexcept
{
    switch (level)
    {
    case LogLevel::Error:
        return spdlog::level::err;
    case LogLevel::Warn:
        return spdlog::level::warn;
    case LogLevel::Info:
        return spdlog::level::info;
    case LogLevel::Debug:
        return spdlog::level::debug;
    case LogLevel::Trace:
        return spdlog::level::trace;
    }

    return spdlog::level::err;
}

CSpdLogger::CSpdLogger(std::shared_ptr<spdlog::logger> pLogger)
    : m_pLogger{std::move(pLogger)}
{
}

void CSpdLogger::Log(LogLevel level, std::string_view message) noexcept
{
    m_pLogger->log(GetSpdlogLevel(level), message);
}
