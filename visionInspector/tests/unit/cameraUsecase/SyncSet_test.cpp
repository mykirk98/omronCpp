#include "SyncSet.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "LocalTime.h"

using testing::DoubleEq;
using testing::ElementsAre;
using testing::Optional;

using ClockNames = std::vector<std::optional<std::string>>;

// A time of the size that cameras write, which a floating point number cannot hold to the nanosecond.
static constexpr int64_t NOW_NS = 1'798'866'206'412'345'601;
// A clock that started with its camera is far away from the others.
static constexpr int64_t SINCE_START_NS = 81'234'567'891;

/** @brief Make the shot of a camera whose image was saved and that followed a clock. */
static SetShot MakeShot(int iClockNumber, int64_t cameraTimeNs, double exposureMs)
{
    return {.image = "001.bmp", .clockNumber = iClockNumber, .cameraTimeNs = cameraTimeNs, .exposureMs = exposureMs, .gainDb = 0.0};
}

static SetShot MakeShotWithoutClock()
{
    return {.image = "001.bmp", .exposureMs = 10.0, .gainDb = 0.0};
}

/** @brief Make the shot of a camera whose image did not arrive. */
static SetShot MakeMissing(MissingReason reason)
{
    return {.missing = reason};
}

static SetSpread Measure(std::vector<SetShot> shots)
{
    return sets::MeasureSpread({.number = 1, .shots = std::move(shots)});
}

TEST(SyncSetTest, shouldNumberTheClocksInTheOrderInWhichTheyFirstAppear)
{
    EXPECT_THAT(sets::NumberClocks(ClockNames{"clock-b", "clock-a", "clock-b", "clock-c", "clock-a"}), ElementsAre(1, 2, 1, 3, 2));
}

TEST(SyncSetTest, shouldNotNumberACameraThatFollowsNoClock)
{
    EXPECT_THAT(sets::NumberClocks(ClockNames{std::nullopt, "clock-b", std::nullopt, "clock-a"}), ElementsAre(std::nullopt, 1, std::nullopt, 2));
}

TEST(SyncSetTest, shouldMeasureNoSpreadBetweenCamerasThatStartedToExposeTogether)
{
    const SetSpread spread = Measure({MakeShot(1, NOW_NS + 13'900'000, 13.9), MakeShot(1, NOW_NS + 111'300'000, 111.3)});

    EXPECT_EQ(spread.milliseconds, 0.0);
    EXPECT_FALSE(spread.bSplit);
}

TEST(SyncSetTest, shouldMeasureFromTheFirstCameraToTheLastWhenAllFollowOneClock)
{
    const SetSpread spread = Measure({MakeShot(1, NOW_NS + 45'345'000 + 120'000, 45.345),
                                      MakeShot(1, NOW_NS + 111'289'000 + 340'000, 111.289),
                                      MakeShot(1, NOW_NS + 13'936'000, 13.936),
                                      MakeShot(1, NOW_NS + 45'345'000 + 50'000, 45.345)});

    EXPECT_THAT(spread.milliseconds, Optional(DoubleEq(0.34)));
    EXPECT_FALSE(spread.bSplit);
}

TEST(SyncSetTest, shouldNotLoseNanosecondsOfATimeAsLargeAsTheOneOfToday)
{
    const SetSpread spread = Measure({MakeShot(1, NOW_NS, 10.0), MakeShot(1, NOW_NS + 340'001, 10.0)});

    EXPECT_THAT(spread.milliseconds, Optional(DoubleEq(0.340001)));
}

TEST(SyncSetTest, shouldTakeTheLargestSpreadWithinOneClockWhenThereAreTwo)
{
    const SetShot first = MakeShot(1, NOW_NS, 10.0);
    const SetShot other = MakeShot(2, SINCE_START_NS, 10.0);

    const SetSpread secondIsLarger = Measure({first, other, MakeShot(1, NOW_NS + 100'000, 10.0), MakeShot(2, SINCE_START_NS + 300'000, 10.0)});
    EXPECT_THAT(secondIsLarger.milliseconds, Optional(DoubleEq(0.3)));
    EXPECT_TRUE(secondIsLarger.bSplit);

    const SetSpread firstIsLarger = Measure({first, other, MakeShot(1, NOW_NS + 400'000, 10.0), MakeShot(2, SINCE_START_NS + 300'000, 10.0)});
    EXPECT_THAT(firstIsLarger.milliseconds, Optional(DoubleEq(0.4)));
    EXPECT_TRUE(firstIsLarger.bSplit);
}

TEST(SyncSetTest, shouldTakeTheLargestSpreadWithinOneClockWhenThereAreThree)
{
    const SetSpread spread = Measure({MakeShot(1, NOW_NS, 10.0),
                                      MakeShot(2, SINCE_START_NS, 10.0),
                                      MakeShot(3, 2 * SINCE_START_NS, 10.0),
                                      MakeShot(1, NOW_NS + 100'000, 10.0),
                                      MakeShot(2, SINCE_START_NS + 300'000, 10.0)});

    EXPECT_THAT(spread.milliseconds, Optional(DoubleEq(0.3)));
    EXPECT_TRUE(spread.bSplit);
}

TEST(SyncSetTest, shouldMeasureTheOtherClockWhenOneHasASingleCamera)
{
    const SetSpread spread = Measure({MakeShot(1, SINCE_START_NS, 10.0), MakeShot(2, NOW_NS, 10.0), MakeShot(2, NOW_NS + 200'000, 10.0)});

    EXPECT_THAT(spread.milliseconds, Optional(DoubleEq(0.2)));
    EXPECT_TRUE(spread.bSplit);
}

TEST(SyncSetTest, shouldNotMeasureWhenNoTwoCamerasFollowTheSameClock)
{
    const SetSpread spread = Measure({MakeShot(1, NOW_NS, 10.0), MakeShot(2, SINCE_START_NS, 10.0)});

    EXPECT_EQ(spread.milliseconds, std::nullopt);
    EXPECT_TRUE(spread.bSplit);
}

TEST(SyncSetTest, shouldNotMeasureWhenACameraFollowsNoClock)
{
    const SetShot first = MakeShot(1, NOW_NS, 10.0);
    const SetShot second = MakeShot(1, NOW_NS + 200'000, 10.0);

    const SetSpread oneClock = Measure({first, second, MakeShotWithoutClock()});
    EXPECT_EQ(oneClock.milliseconds, std::nullopt);
    EXPECT_FALSE(oneClock.bSplit);

    const SetSpread twoClocks = Measure({first, second, MakeShotWithoutClock(), MakeShot(2, SINCE_START_NS, 10.0)});
    EXPECT_EQ(twoClocks.milliseconds, std::nullopt);
    EXPECT_TRUE(twoClocks.bSplit);

    const SetSpread noClock = Measure({MakeShotWithoutClock(), MakeShotWithoutClock()});
    EXPECT_EQ(noClock.milliseconds, std::nullopt);
    EXPECT_FALSE(noClock.bSplit);
}

TEST(SyncSetTest, shouldMeasureOnlyTheCamerasWhoseImagesArrived)
{
    const SetSpread spread = Measure({MakeMissing(MissingReason::NotConnected), MakeShot(1, NOW_NS, 10.0), MakeMissing(MissingReason::Inspecting), MakeMissing(MissingReason::NoImage), MakeShot(1, NOW_NS + 200'000, 10.0)});

    EXPECT_THAT(spread.milliseconds, Optional(DoubleEq(0.2)));
    EXPECT_FALSE(spread.bSplit);
}

// The clock is read before the signal is sent, so it is known even for a camera whose image then does not arrive.
TEST(SyncSetTest, shouldNotMeasureACameraWhoseImageDidNotArriveEvenIfItsClockIsKnown)
{
    SetShot sameClock = MakeMissing(MissingReason::NoImage);
    sameClock.clockNumber = 1;
    SetShot otherClock = MakeMissing(MissingReason::NoImage);
    otherClock.clockNumber = 2;

    const SetSpread spread = Measure({MakeShot(1, NOW_NS, 10.0), sameClock, otherClock, MakeShot(1, NOW_NS + 200'000, 10.0)});

    EXPECT_THAT(spread.milliseconds, Optional(DoubleEq(0.2)));
    EXPECT_FALSE(spread.bSplit);
}

TEST(SyncSetTest, shouldNotMeasureTheImageOfOneCameraAlone)
{
    const SetSpread spread = Measure({MakeMissing(MissingReason::NoImage), MakeShot(1, NOW_NS, 10.0)});

    EXPECT_EQ(spread.milliseconds, std::nullopt);
    EXPECT_FALSE(spread.bSplit);
}

TEST(SyncSetTest, shouldMeasureACameraWhoseImageCouldNotBeSaved)
{
    SetShot notSaved = MakeShot(1, NOW_NS + 500'000, 10.0);
    notSaved.image.clear();
    notSaved.missing = MissingReason::NotSaved;

    const SetSpread spread = Measure({MakeShot(1, NOW_NS, 10.0), MakeShot(1, NOW_NS + 200'000, 10.0), notSaved});

    EXPECT_THAT(spread.milliseconds, Optional(DoubleEq(0.5)));
}

TEST(SyncSetTest, shouldNotMeasureWhenACameraWhoseImageCouldNotBeSavedFollowsNoClock)
{
    SetShot notSaved = MakeShotWithoutClock();
    notSaved.image.clear();
    notSaved.missing = MissingReason::NotSaved;

    const SetSpread spread = Measure({MakeShot(1, NOW_NS, 10.0), MakeShot(1, NOW_NS + 200'000, 10.0), notSaved});

    EXPECT_EQ(spread.milliseconds, std::nullopt);
}

TEST(SyncSetTest, shouldCountTheImagesThatWereSaved)
{
    SetShot notSaved = MakeShot(1, NOW_NS, 10.0);
    notSaved.image.clear();
    notSaved.missing = MissingReason::NotSaved;

    EXPECT_EQ(sets::CountSaved({.number = 1, .shots = {MakeShot(1, NOW_NS, 10.0), MakeMissing(MissingReason::NoImage), notSaved, MakeShotWithoutClock()}}), 2);
    EXPECT_EQ(sets::CountSaved({.number = 1, .shots = {MakeMissing(MissingReason::NotConnected), MakeMissing(MissingReason::Inspecting)}}), 0);
}

TEST(SyncSetTest, shouldWriteATimeWithItsMillisecondsAndItsDistanceFromUtc)
{
    EXPECT_EQ(sets::FormatTime({.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3, .iSecond = 26, .iUtcOffsetMinutes = 540, .iMillisecond = 412}), "2026-12-29T14:03:26.412+09:00");
}

TEST(SyncSetTest, shouldGiveEveryNumberOfATimeItsFullWidth)
{
    EXPECT_EQ(sets::FormatTime({.iYear = 2027, .iMonth = 1, .iDay = 2, .iHour = 3, .iMinute = 4, .iSecond = 5, .iUtcOffsetMinutes = 0, .iMillisecond = 7}), "2027-01-02T03:04:05.007+00:00");
}

TEST(SyncSetTest, shouldWriteADistanceFromUtcThatIsNegativeOrNotAWholeHour)
{
    LocalTime time{.iYear = 2026, .iMonth = 12, .iDay = 29, .iHour = 14, .iMinute = 3, .iSecond = 26, .iMillisecond = 412};

    time.iUtcOffsetMinutes = 330;
    EXPECT_EQ(sets::FormatTime(time), "2026-12-29T14:03:26.412+05:30");
    time.iUtcOffsetMinutes = -240;
    EXPECT_EQ(sets::FormatTime(time), "2026-12-29T14:03:26.412-04:00");
    time.iUtcOffsetMinutes = -150;
    EXPECT_EQ(sets::FormatTime(time), "2026-12-29T14:03:26.412-02:30");
    time.iUtcOffsetMinutes = -30;
    EXPECT_EQ(sets::FormatTime(time), "2026-12-29T14:03:26.412-00:30");
}
