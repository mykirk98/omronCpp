#include "SpdLogger.h"

#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <gtest/gtest.h>
#include <spdlog/logger.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/ostream_sink.h>

#include "ILogger.h"

class CSpdLoggerTest : public testing::Test
{
protected:
    CSpdLoggerTest()
        : m_pLogger{std::make_shared<spdlog::logger>("test", std::make_shared<spdlog::sinks::ostream_sink_mt>(m_text))}
    {
        m_pLogger->set_level(spdlog::level::trace);
        m_pLogger->set_pattern("[%l] %v");
    }

    std::ostringstream m_text; ///< What was logged so far
    std::shared_ptr<spdlog::logger> m_pLogger;
};

TEST_F(CSpdLoggerTest, shouldLogEachLevelUnderItsName)
{
    CSpdLogger logger{m_pLogger};

    logger.Log(LogLevel::Error, "a");
    logger.Log(LogLevel::Warn, "b");
    logger.Log(LogLevel::Info, "c");
    logger.Log(LogLevel::Debug, "d");
    logger.Log(LogLevel::Trace, "e");

    EXPECT_EQ(m_text.str(), "[error] a\n[warning] b\n[info] c\n[debug] d\n[trace] e\n");
}

TEST_F(CSpdLoggerTest, shouldLogTheMessageAsItIs)
{
    CSpdLogger logger{m_pLogger};

    // These mean something in a format or in a pattern of spdlog.
    logger.Log(LogLevel::Info, "folder_changed folder=/너트/{}/{0}/%v/%%");

    EXPECT_EQ(m_text.str(), "[info] folder_changed folder=/너트/{}/{0}/%v/%%\n");
}

TEST_F(CSpdLoggerTest, shouldLogOnlyThePartOfATextThatItGets)
{
    CSpdLogger logger{m_pLogger};
    const std::string sText = "app_started and more";

    logger.Log(LogLevel::Info, std::string_view{sText}.substr(0, 11));

    EXPECT_EQ(m_text.str(), "[info] app_started\n");
}

/**
 * @brief Sink that cannot write anything.
 */
class CBrokenSink final : public spdlog::sinks::base_sink<std::mutex>
{
protected:
    void sink_it_(const spdlog::details::log_msg& /*message*/) override
    {
        throw std::runtime_error{"disk full"};
    }

    void flush_() override
    {
    }
};

TEST_F(CSpdLoggerTest, shouldGoOnAfterALineThatCannotBeWritten)
{
    m_pLogger->sinks().insert(m_pLogger->sinks().begin(), std::make_shared<CBrokenSink>());
    CSpdLogger logger{m_pLogger};

    // `Log` is noexcept, so an exception would end the test here.
    logger.Log(LogLevel::Error, "a");
    logger.Log(LogLevel::Info, "b");

    EXPECT_EQ(m_text.str(), "[error] a\n[info] b\n");
}
