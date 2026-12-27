#pragma once

#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <spdlog/fwd.h>

/**
 * @brief Logger that collects its messages in memory. It must outlive the code that it is handed to.
 */
class CCapturedLog final
{
public:
    CCapturedLog();
    ~CCapturedLog() = default;

    CCapturedLog(const CCapturedLog&) = delete;
    CCapturedLog& operator=(const CCapturedLog&) = delete;
    CCapturedLog(CCapturedLog&&) = delete;
    CCapturedLog& operator=(CCapturedLog&&) = delete;

    /**
     * @brief Get the logger to hand to the code under test.
     * @return Logger that keeps messages of every level
     */
    const std::shared_ptr<spdlog::logger>& GetLogger() const noexcept;

    /**
     * @brief Get what was logged so far, once no other thread is logging.
     * @return Lines such as `[info] message`, one for each message without a line break
     */
    std::vector<std::string> GetLines() const;

private:
    std::ostringstream m_text; // The logger writes into it, so it is destroyed after the logger.
    std::shared_ptr<spdlog::logger> m_pLogger;
};
