#include "LogEvent.h"

#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "FakeLogger.h"
#include "ILogger.h"

using testing::ElementsAre;

/** @brief Log a value under the name `v` and read how the line spells it. */
static std::string LogValue(const std::string& sValue)
{
    CFakeLogger logger;
    LogEvent(logger, LogLevel::Info, "e", {{.key = "v", .sValue = sValue}});

    const std::vector<std::string> lines = logger.GetLines();
    const std::string sStart = "[info] e v=";
    if (lines.size() != 1 || !lines.front().starts_with(sStart))
    {
        return "not one line with one value";
    }

    return lines.front().substr(sStart.size());
}

TEST(LogEventTest, shouldLogOnlyTheEventWithoutFields)
{
    CFakeLogger logger;

    LogEvent(logger, LogLevel::Info, "app_stopped");

    EXPECT_THAT(logger.GetLines(), ElementsAre("[info] app_stopped"));
}

TEST(LogEventTest, shouldLogTheFieldsInTheGivenOrder)
{
    CFakeLogger logger;

    LogEvent(logger, LogLevel::Info, "capture_started", {{.key = "camera", .sValue = "12MP_2"}, {.key = "sensitivity", .sValue = "5"}, {.key = "again", .sValue = "true"}});

    EXPECT_THAT(logger.GetLines(), ElementsAre("[info] capture_started camera=12MP_2 sensitivity=5 again=true"));
}

TEST(LogEventTest, shouldLogEveryEventWithItsLevel)
{
    CFakeLogger logger;

    LogEvent(logger, LogLevel::Error, "first");
    LogEvent(logger, LogLevel::Warn, "second");
    LogEvent(logger, LogLevel::Debug, "third");

    EXPECT_THAT(logger.GetLines(), ElementsAre("[error] first", "[warning] second", "[debug] third"));
}

TEST(LogEventTest, shouldKeepAValueThatNeedsNoQuotes)
{
    EXPECT_EQ(LogValue("/Users/name/metal_nut/001.png"), "/Users/name/metal_nut/001.png");
    EXPECT_EQ(LogValue("너트"), "너트");
    EXPECT_EQ(LogValue(R"(C:\nuts)"), R"(C:\nuts)");
}

TEST(LogEventTest, shouldQuoteAValueWithBlanks)
{
    EXPECT_EQ(LogValue("5초 동안 이미지가 오지 않음"), R"("5초 동안 이미지가 오지 않음")");
    EXPECT_EQ(LogValue("a\tb"), "\"a\tb\"");
}

TEST(LogEventTest, shouldQuoteAValueWithAnEqualsSign)
{
    EXPECT_EQ(LogValue("a=b"), R"("a=b")");
}

TEST(LogEventTest, shouldQuoteAnEmptyValue)
{
    EXPECT_EQ(LogValue(""), R"("")");
}

TEST(LogEventTest, shouldEscapeQuotesAndBackslashesInAQuotedValue)
{
    EXPECT_EQ(LogValue(R"(a"b)"), R"("a\"b")");
    EXPECT_EQ(LogValue(R"(C:\my nuts\)"), R"("C:\\my nuts\\")");
}

TEST(LogEventTest, shouldStayOnOneLineWhenAValueHasLineBreaks)
{
    EXPECT_EQ(LogValue("a\nb"), R"("a\nb")");
    EXPECT_EQ(LogValue("\n\n"), R"("\n\n")");
    EXPECT_EQ(LogValue("a\r\nb\rc"), R"("a\nb\nc")");
}
