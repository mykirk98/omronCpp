#pragma once

#include <memory>
#include <string_view>

#include <spdlog/fwd.h>

#include "ILogger.h"

/**
 * @brief Logs through a logger of spdlog, which decides where the lines go and which levels are kept.
 */
class CSpdLogger final : public ILogger
{
public:
    /**
     * @param pLogger Logger that gets every line, such as the one of `CLogFile`.
     */
    explicit CSpdLogger(std::shared_ptr<spdlog::logger> pLogger);

    /** @brief A line that cannot be written is lost, and spdlog tells the cause on the standard error. */
    void Log(LogLevel level, std::string_view message) noexcept override;

private:
    std::shared_ptr<spdlog::logger> m_pLogger;
};
