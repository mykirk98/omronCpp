#include "SystemClock.h"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <optional>
#include <ostream>
#include <string>
#include <thread>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "LocalTime.h"

using testing::AllOf;
using testing::Each;
using testing::Ge;
using testing::Le;

using UtcTime = std::chrono::sys_time<std::chrono::milliseconds>;

/** @brief Read the time of the computer in UTC, without the part of a millisecond that `LocalTime` does not have. */
static UtcTime ReadUtc()
{
    return std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
}

/** @brief Turn a local time back into UTC, or into nothing when a clock on the wall cannot show it. */
static std::optional<UtcTime> ToUtc(const LocalTime& time)
{
    const std::chrono::year_month_day day{std::chrono::year{time.iYear}, std::chrono::month{static_cast<unsigned int>(time.iMonth)}, std::chrono::day{static_cast<unsigned int>(time.iDay)}};
    const std::chrono::hh_mm_ss<std::chrono::milliseconds> clock{std::chrono::hours{time.iHour} + std::chrono::minutes{time.iMinute} + std::chrono::seconds{time.iSecond} + std::chrono::milliseconds{time.iMillisecond}};
    if (!day.ok() || clock.hours().count() != time.iHour || clock.minutes().count() != time.iMinute || clock.seconds().count() != time.iSecond || clock.hours() >= std::chrono::days{1})
    {
        return std::nullopt;
    }

    return std::chrono::sys_days{day} + clock.to_duration() - std::chrono::minutes{time.iUtcOffsetMinutes};
}

namespace
{
/**
 * @brief Moves this process to another time zone while this object lives.
 */
class CTimeZone final
{
public:
    /**
     * @param sRule Time zone as the environment variable `TZ` has it.
     */
    explicit CTimeZone(const std::string& sRule)
    {
        if (const char* const pszOld = std::getenv("TZ"))
        {
            m_old = pszOld;
        }
        setenv("TZ", sRule.c_str(), 1);
        tzset();
    }

    ~CTimeZone()
    {
        if (m_old)
        {
            setenv("TZ", m_old->c_str(), 1);
        }
        else
        {
            unsetenv("TZ");
        }
        tzset();
    }

    CTimeZone(const CTimeZone&) = delete;
    CTimeZone& operator=(const CTimeZone&) = delete;
    CTimeZone(CTimeZone&&) = delete;
    CTimeZone& operator=(CTimeZone&&) = delete;

private:
    std::optional<std::string> m_old;
};
} // namespace

struct Zone
{
    std::string sName;         ///< Name of the test
    std::string sRule;         ///< Value of `TZ`, written out so that no list of time zones has to be installed
    int iUtcOffsetMinutes = 0; ///< Local time minus UTC, in minutes
};

static void PrintTo(const Zone& zone, std::ostream* pStream)
{
    *pStream << zone.sName;
}

class CSystemClockTest : public testing::TestWithParam<Zone>
{
protected:
    const CTimeZone m_zone{GetParam().sRule};
    const CSystemClock m_clock;
};

TEST_P(CSystemClockTest, shouldTellHowFarLocalTimeIsFromUtc)
{
    EXPECT_EQ(m_clock.Now().iUtcOffsetMinutes, GetParam().iUtcOffsetMinutes);
}

TEST_P(CSystemClockTest, shouldShowThisMoment)
{
    const UtcTime before = ReadUtc();
    const LocalTime now = m_clock.Now();
    const UtcTime after = ReadUtc();

    const std::optional<UtcTime> utc = ToUtc(now);
    ASSERT_TRUE(utc.has_value());
    EXPECT_THAT(*utc, AllOf(Ge(before), Le(after)));
}

/** @brief Get the name of a test from its time zone. */
static std::string GetName(const testing::TestParamInfo<Zone>& info)
{
    return info.param.sName;
}

// In a rule the sign is that of UTC minus local time, and the last two stay on summer time all year.
INSTANTIATE_TEST_SUITE_P(Zones, CSystemClockTest,
                         testing::Values(
                             Zone{"Utc", "UTC0", 0},
                             Zone{"Seoul", "KST-9", 540},
                             Zone{"Kolkata", "IST-5:30", 330},
                             Zone{"Kathmandu", "<+0545>-5:45", 345},
                             Zone{"Marquesas", "<-0930>9:30", -570},
                             Zone{"FirstOnTheCalendar", "<+14>-14", 840},
                             Zone{"LastOnTheCalendar", "<-12>12", -720},
                             Zone{"NewYorkInSummer", "EST5EDT,0/0,J365/25", -240},
                             Zone{"NewfoundlandInSummer", "NST3:30NDT,0/0,J365/25", -150}),
                         GetName);

TEST(CSystemClockThreadTest, shouldTellTheTimeToSeveralThreadsAtOnce)
{
    // Down to the second all threads read the same time except when the second changes, so only there can one of them get the
    // reading of another, or a second and a millisecond that were read apart. With this many threads and this much time, either
    // mistake shows nearly every time.
    constexpr int THREADS = 64;
    constexpr std::chrono::milliseconds AROUND_THE_CHANGE{50};
    const CTimeZone zone{"<+0545>-5:45"};
    const CSystemClock clock;
    const std::chrono::sys_seconds change = std::chrono::ceil<std::chrono::seconds>(std::chrono::system_clock::now() + AROUND_THE_CHANGE);
    std::this_thread::sleep_until(change - AROUND_THE_CHANGE);

    std::vector<int> wrongReadings(THREADS, 0);
    {
        std::vector<std::jthread> threads;
        for (int& iWrong : wrongReadings)
        {
            threads.emplace_back([&] {
                while (std::chrono::system_clock::now() < change + AROUND_THE_CHANGE)
                {
                    const UtcTime before = ReadUtc();
                    const std::optional<UtcTime> utc = ToUtc(clock.Now());
                    if (!utc || *utc < before || *utc > ReadUtc())
                    {
                        ++iWrong;
                    }
                }
            });
        }
    }

    EXPECT_THAT(wrongReadings, Each(0));
}
