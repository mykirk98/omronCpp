#include "CapturedLog.h"

#include <spdlog/logger.h>
#include <spdlog/sinks/ostream_sink.h>

CCapturedLog::CCapturedLog()
    : m_pLogger(std::make_shared<spdlog::logger>("test", std::make_shared<spdlog::sinks::ostream_sink_mt>(m_text)))
{
    m_pLogger->set_level(spdlog::level::trace);
    m_pLogger->set_pattern("[%l] %v");
}

const std::shared_ptr<spdlog::logger>& CCapturedLog::GetLogger() const noexcept
{
    return m_pLogger;
}

std::vector<std::string> CCapturedLog::GetLines() const
{
    std::vector<std::string> lines;
    std::istringstream text{m_text.str()};
    for (std::string sLine; std::getline(text, sLine);)
    {
        lines.push_back(sLine);
    }
    return lines;
}
