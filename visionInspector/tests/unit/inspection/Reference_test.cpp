#include "Reference.h"

#include <algorithm>
#include <cmath>
#include <expected>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "Comparison.h"
#include "LocalTime.h"
#include "SampleReference.h"

static constexpr double NOT_A_NUMBER = std::numeric_limits<double>::quiet_NaN();
static constexpr double ENDLESS = std::numeric_limits<double>::infinity();
static constexpr int LAST = MAP_SIZE - 1;

/**
 * @brief Change valid values and try to make a reference from them.
 * @return Name of the wrong value, or an empty text when the reference was made.
 */
static std::string FindWrongValue(const std::function<void(ReferenceData&)>& change)
{
    ReferenceData data = MakeSampleReferenceData("nut");
    change(data);
    const std::expected<CReference, std::string> reference = CReference::Create(data);
    return reference.has_value() ? "" : reference.error();
}

static std::string FindWrongTime(const std::function<void(LocalTime&)>& change)
{
    return FindWrongValue([&change](ReferenceData& data) { change(data.createdAt); });
}

static bool AreSame(const cv::Mat& left, const cv::Mat& right)
{
    return left.size() == right.size() && left.type() == right.type() && cv::norm(left, right, cv::NORM_INF) == 0.0;
}

static cv::Mat MakeLightness(float lightness)
{
    return cv::Mat{MAP_SIZE, MAP_SIZE, CV_32FC1, cv::Scalar{lightness}};
}

/** @brief Find the middle of the cells whose lightness is above 70. */
static cv::Point FindBrightPlace(const cv::Mat& lightness)
{
    std::vector<cv::Point> cells;
    cv::findNonZero(lightness > 70.0, cells);
    const cv::Scalar middle = cv::mean(cells);
    return {cvRound(middle[0]), cvRound(middle[1])};
}

TEST(ReferenceTest, shouldKeepTheValuesItWasMadeFrom)
{
    const ReferenceData data = MakeSampleReferenceData("nut");

    const std::expected<CReference, std::string> reference = CReference::Create(data);

    ASSERT_TRUE(reference.has_value()) << reference.error();
    const ReferenceData& kept = reference->GetData();
    EXPECT_EQ(kept.sName, "nut");
    EXPECT_EQ(kept.createdAt, data.createdAt);
    EXPECT_EQ(kept.iImageCount, data.iImageCount);
    EXPECT_EQ(kept.iImageWidth, data.iImageWidth);
    EXPECT_EQ(kept.iImageHeight, data.iImageHeight);
    EXPECT_EQ(kept.iLevel, data.iLevel);
    EXPECT_EQ(kept.scale, data.scale);
    EXPECT_EQ(kept.iSymmetry, data.iSymmetry);
    EXPECT_TRUE(AreSame(kept.solid, data.solid));
    EXPECT_TRUE(AreSame(kept.open, data.open));
    EXPECT_TRUE(AreSame(kept.mean, data.mean));
    EXPECT_TRUE(AreSame(kept.spread, data.spread));
    EXPECT_EQ(kept.limits, data.limits);
    ASSERT_EQ(kept.otherShapes.size(), 1U);
    EXPECT_TRUE(AreSame(kept.otherShapes[0], data.otherShapes[0]));
}

TEST(ReferenceTest, shouldNotChangeWhenTheMapsOfTheCallerChange)
{
    ReferenceData data = MakeSampleReferenceData("nut");
    const std::expected<CReference, std::string> reference = CReference::Create(data);
    ASSERT_TRUE(reference.has_value()) << reference.error();

    for (cv::Mat map : {data.solid, data.open, data.mean, data.spread, data.otherShapes[0]})
    {
        map.setTo(cv::Scalar::all(1.0));
    }

    const CReference untouched = MakeSampleReference("nut");
    EXPECT_TRUE(AreSame(reference->GetData().solid, untouched.GetData().solid));
    EXPECT_TRUE(AreSame(reference->GetData().open, untouched.GetData().open));
    EXPECT_TRUE(AreSame(reference->GetData().mean, untouched.GetData().mean));
    EXPECT_TRUE(AreSame(reference->GetData().spread, untouched.GetData().spread));
    EXPECT_TRUE(AreSame(reference->GetData().otherShapes[0], untouched.GetData().otherShapes[0]));
    EXPECT_TRUE(AreSame(reference->GetShape().GetSolid(), untouched.GetShape().GetSolid()));
    EXPECT_TRUE(AreSame(reference->GetInside(), untouched.GetInside()));
    EXPECT_TRUE(AreSame(reference->GetComparison().GetLightnessRange().highest, untouched.GetComparison().GetLightnessRange().highest));
    EXPECT_TRUE(AreSame(reference->GetOtherComparisons().at(0).GetLightnessRange().highest, untouched.GetOtherComparisons().at(0).GetLightnessRange().highest));
}

TEST(ReferenceTest, shouldRejectAnEmptyName)
{
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.sName.clear(); }), "name");
}

TEST(ReferenceTest, shouldRejectATimeThatNoClockShows)
{
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iYear = 0; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iYear = 10000; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iMonth = 0; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iMonth = 13; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iMonth = 256 + 12; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iDay = 0; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iDay = 32; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iDay = 256 + 27; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iHour = -1; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iHour = 24; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iMinute = -1; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iMinute = 60; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iSecond = -1; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iSecond = 60; }), "created_at");
}

TEST(ReferenceTest, shouldAcceptTheFirstAndTheLastMomentOfTheCalendar)
{
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time = {.iYear = 1, .iMonth = 1, .iDay = 1}; }), "");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time = {.iYear = 9999, .iMonth = 12, .iDay = 31, .iHour = 23, .iMinute = 59, .iSecond = 59}; }), "");
}

TEST(ReferenceTest, shouldRejectADayThatItsMonthDoesNotHave)
{
    const auto findWrongDate = [](int iYear, int iMonth, int iDay) {
        return FindWrongTime([=](LocalTime& time) { time = {.iYear = iYear, .iMonth = iMonth, .iDay = iDay}; });
    };

    EXPECT_EQ(findWrongDate(2026, 4, 31), "created_at");
    EXPECT_EQ(findWrongDate(2026, 2, 29), "created_at");
    EXPECT_EQ(findWrongDate(2100, 2, 29), "created_at");
    EXPECT_EQ(findWrongDate(2028, 2, 29), "");
    EXPECT_EQ(findWrongDate(2026, 12, 31), "");
}

TEST(ReferenceTest, shouldRejectAUtcOffsetOfADayOrMore)
{
    static constexpr int DAY = 24 * 60;

    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iUtcOffsetMinutes = DAY; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iUtcOffsetMinutes = -DAY; }), "created_at");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iUtcOffsetMinutes = DAY - 1; }), "");
    EXPECT_EQ(FindWrongTime([](LocalTime& time) { time.iUtcOffsetMinutes = 1 - DAY; }), "");
}

TEST(ReferenceTest, shouldRejectFewerThanTwentyImages)
{
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iImageCount = 19; }), "image_count");
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iImageCount = 20; }), "");
}

TEST(ReferenceTest, shouldRejectAnImageSizeBelowOne)
{
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iImageWidth = 0; }), "image_width");
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iImageHeight = 0; }), "image_height");
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iImageWidth = data.iImageHeight = 1; }), "");
}

TEST(ReferenceTest, shouldRejectALevelThatIsNoGrayLevel)
{
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iLevel = -1; }), "level");
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iLevel = 256; }), "level");
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iLevel = 0; }), "");
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iLevel = 255; }), "");
}

TEST(ReferenceTest, shouldRejectAScaleThatIsNotAFiniteNumberAboveZero)
{
    for (const double scale : {0.0, -0.99, NOT_A_NUMBER, ENDLESS, -ENDLESS})
    {
        EXPECT_EQ(FindWrongValue([scale](ReferenceData& data) { data.scale = scale; }), "scale") << scale;
    }
}

TEST(ReferenceTest, shouldRejectASymmetryOutsideOneToTwelve)
{
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iSymmetry = 0; }), "symmetry");
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iSymmetry = 13; }), "symmetry");
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iSymmetry = 1; }), "");
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.iSymmetry = 12; }), "");
}

struct MapCase
{
    std::string sName;                              ///< Name of the map in the reference file
    std::function<cv::Mat&(ReferenceData&)> select; ///< Finds the map in the values
};

static const std::vector<MapCase>& GetMapCases()
{
    static const std::vector<MapCase> cases{
        {"solid", [](ReferenceData& data) -> cv::Mat& { return data.solid; }},
        {"open", [](ReferenceData& data) -> cv::Mat& { return data.open; }},
        {"mean", [](ReferenceData& data) -> cv::Mat& { return data.mean; }},
        {"spread", [](ReferenceData& data) -> cv::Mat& { return data.spread; }},
        {"other_shapes", [](ReferenceData& data) -> cv::Mat& { return data.otherShapes.emplace_back(MakeLightness(50.0F)); }}};
    return cases;
}

TEST(ReferenceTest, shouldRejectAMapOfAnotherSize)
{
    for (const MapCase& map : GetMapCases())
    {
        const auto findWrongMap = [&map](const std::function<cv::Mat(const cv::Mat&)>& change) {
            return FindWrongValue([&](ReferenceData& data) {
                cv::Mat& selected = map.select(data);
                selected = change(selected);
            });
        };

        EXPECT_EQ(findWrongMap([](const cv::Mat&) { return cv::Mat{}; }), map.sName) << "empty";
        EXPECT_EQ(findWrongMap([](const cv::Mat& valid) { return valid.rowRange(0, LAST); }), map.sName) << "a row less";
        EXPECT_EQ(findWrongMap([](const cv::Mat& valid) { return valid.colRange(0, LAST); }), map.sName) << "a column less";
        EXPECT_EQ(findWrongMap([](const cv::Mat& valid) { return cv::Mat{std::vector<int>{MAP_SIZE, MAP_SIZE, 1}, valid.type(), cv::Scalar::all(1.0)}; }), map.sName) << "three dimensions";
    }
}

TEST(ReferenceTest, shouldRejectAMapOfAnotherFormat)
{
    for (const MapCase& map : GetMapCases())
    {
        for (const int iType : {CV_8UC1, CV_8SC1, CV_8UC3, CV_32FC1, CV_32FC3, CV_64FC1, CV_64FC3})
        {
            bool bValidType = false;
            const std::string sWrongValue = FindWrongValue([&](ReferenceData& data) {
                cv::Mat& selected = map.select(data);
                bValidType = selected.type() == iType;
                selected = cv::Mat{MAP_SIZE, MAP_SIZE, iType, cv::Scalar::all(1.0)};
            });

            EXPECT_EQ(sWrongValue, bValidType ? "" : map.sName) << map.sName << " of type " << cv::typeToString(iType);
        }
    }
}

TEST(ReferenceTest, shouldRejectACellThatIsNotAFiniteNumber)
{
    for (const double value : {NOT_A_NUMBER, ENDLESS, -ENDLESS})
    {
        const float cell = static_cast<float>(value);

        EXPECT_EQ(FindWrongValue([cell](ReferenceData& data) { data.mean.at<cv::Vec3f>(0, 0)[0] = cell; }), "mean") << value;
        EXPECT_EQ(FindWrongValue([cell](ReferenceData& data) { data.mean.at<cv::Vec3f>(LAST, LAST)[2] = cell; }), "mean") << value;
        EXPECT_EQ(FindWrongValue([cell](ReferenceData& data) { data.spread.at<cv::Vec3f>(0, 0)[0] = cell; }), "spread") << value;
        EXPECT_EQ(FindWrongValue([cell](ReferenceData& data) { data.spread.at<cv::Vec3f>(LAST, LAST)[2] = cell; }), "spread") << value;
        EXPECT_EQ(FindWrongValue([cell](ReferenceData& data) { data.otherShapes[0].at<float>(LAST, LAST) = cell; }), "other_shapes") << value;
    }
}

TEST(ReferenceTest, shouldRejectASpreadBelowZero)
{
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.spread.at<cv::Vec3f>(LAST, LAST)[2] = -0.001F; }), "spread");
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.spread.setTo(cv::Scalar::all(0.0)); }), "");
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data.spread.setTo(cv::Scalar::all(-0.0)); }), "");
}

TEST(ReferenceTest, shouldRejectALimitThatIsNotAFiniteNumberAboveZero)
{
    for (size_t rule = 0; rule < 3; ++rule)
    {
        for (const double limit : {0.0, -4.0, NOT_A_NUMBER, ENDLESS})
        {
            EXPECT_EQ(FindWrongValue([=](ReferenceData& data) { data.limits.at(rule) = limit; }), "limits") << limit << " for rule " << rule;
        }
    }
}

TEST(ReferenceTest, shouldTellTheFirstWrongValueWhenThereAreSeveral)
{
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data = ReferenceData{}; }), "name");
    EXPECT_EQ(FindWrongValue([](ReferenceData& data) { data = ReferenceData{.sName = "nut"}; }), "created_at");
}

TEST(ReferenceTest, shouldKnowTheOutlineAndTheUnwrappedShape)
{
    ReferenceData data = MakeSampleReferenceData("nut");
    data.solid = cv::Mat::zeros(MAP_SIZE, MAP_SIZE, CV_8UC1);
    data.solid(cv::Rect{75, 75, 200, 200}).setTo(255);

    const std::expected<CReference, std::string> reference = CReference::Create(data);

    ASSERT_TRUE(reference.has_value()) << reference.error();
    // The square reaches 200 pixels to each side of the center of the upright picture, and 283 to its corners.
    ASSERT_EQ(reference->GetShape().GetOutline().size(), 720U);
    for (const cv::Point2d& point : reference->GetShape().GetOutline())
    {
        EXPECT_NEAR(std::max(std::abs(point.x), std::abs(point.y)), 199.5, 1.0) << point;
    }
    const cv::Mat& unwrapped = reference->GetShape().GetUnwrapped();
    ASSERT_EQ(unwrapped.size(), cv::Size(1440, 230)); // Radius 110 to 340
    EXPECT_EQ(cv::countNonZero(unwrapped.rowRange(0, 85) == 255), 85 * 1440);
    EXPECT_EQ(cv::countNonZero(unwrapped.rowRange(178, 230)), 0);
}

TEST(ReferenceTest, shouldKnowTheInsideNineCellsFromTheOutlineAndTheHole)
{
    ReferenceData data = MakeSampleReferenceData("nut");
    data.open = cv::Mat{MAP_SIZE, MAP_SIZE, CV_8UC1, cv::Scalar{127}};
    data.open(cv::Rect{50, 50, 200, 200}).setTo(128);
    data.open(cv::Rect{140, 140, 20, 20}).setTo(127);

    const std::expected<CReference, std::string> reference = CReference::Create(data);

    ASSERT_TRUE(reference.has_value()) << reference.error();
    cv::Mat expected = cv::Mat::zeros(MAP_SIZE, MAP_SIZE, CV_8UC1);
    expected(cv::Rect{59, 59, 182, 182}).setTo(255);
    expected(cv::Rect{131, 131, 38, 38}).setTo(0);
    EXPECT_TRUE(AreSame(reference->GetInside(), expected));
}

TEST(ReferenceTest, shouldKnowTheLightnessRangeOfTheMean)
{
    ReferenceData data = MakeSampleReferenceData("nut");
    data.mean.setTo(cv::Scalar{50.0, 0.0, 0.0});
    data.mean.at<cv::Vec3f>(100, 200)[0] = 90.0F;
    data.mean.at<cv::Vec3f>(300, 200)[0] = 10.0F;

    const std::expected<CReference, std::string> reference = CReference::Create(data);

    ASSERT_TRUE(reference.has_value()) << reference.error();
    const LightnessRange& range = reference->GetComparison().GetLightnessRange();
    EXPECT_EQ(range.highest.at<float>(100, 202), 90.0F);
    EXPECT_EQ(range.highest.at<float>(100, 203), 50.0F);
    EXPECT_EQ(range.lowest.at<float>(300, 202), 10.0F);
    EXPECT_EQ(range.lowest.at<float>(300, 203), 50.0F);
}

TEST(ReferenceTest, shouldCompareWithTheMeanAndTheSpreadInside)
{
    ReferenceData data = MakeSampleReferenceData("nut");
    data.mean.setTo(cv::Scalar{50.0, 1.0, 0.0});
    data.spread.setTo(cv::Scalar::all(0.5));
    data.open.setTo(0);
    data.open.colRange(0, 200).setTo(255);
    const std::expected<CReference, std::string> reference = CReference::Create(data);
    ASSERT_TRUE(reference.has_value()) << reference.error();

    const RuleMaps maps = reference->GetComparison().Compare(cv::Mat{MAP_SIZE, MAP_SIZE, CV_32FC3, cv::Scalar{50.0, 0.0, 0.0}});

    EXPECT_EQ(cv::norm(maps[0], cv::NORM_INF), 0.0);
    EXPECT_NEAR(maps[1].at<float>(175, 100), 1.0 / (0.5 + 0.014) / 1.15, 1e-4);
    EXPECT_GT(maps[1].at<float>(175, 190), 0.0F);
    EXPECT_EQ(maps[1].at<float>(175, 191), 0.0F);
    EXPECT_EQ(cv::norm(maps[2], cv::NORM_INF), 0.0);
}

TEST(ReferenceTest, shouldKnowTheLightnessRangeOfOtherShapesInEveryPosition)
{
    ReferenceData data = MakeSampleReferenceData("nut");
    data.iSymmetry = 4;
    data.otherShapes = {MakeLightness(50.0F), MakeLightness(50.0F)};
    data.otherShapes[0](cv::Rect{98, 38, 5, 5}).setTo(90.0F);
    data.otherShapes[1](cv::Rect{158, 18, 5, 5}).setTo(90.0F);

    const std::expected<CReference, std::string> reference = CReference::Create(data);

    ASSERT_TRUE(reference.has_value()) << reference.error();
    std::vector<cv::Point> placesOfHighest;
    std::vector<cv::Point> placesOfLowest;
    for (const CComparison& comparison : reference->GetOtherComparisons())
    {
        const LightnessRange& range = comparison.GetLightnessRange();
        placesOfHighest.push_back(FindBrightPlace(range.highest));
        placesOfLowest.push_back(FindBrightPlace(range.lowest));
        // The highest lightness spreads the square by two cells, and the lowest leaves only the middle of it.
        EXPECT_GT(cv::countNonZero(range.highest > 70.0), 25);
        EXPECT_EQ(cv::countNonZero(range.lowest > 70.0), 1);
    }
    // The middle of each square, and where it is after every quarter turn around the middle of the map.
    const std::vector<cv::Point> places{{100, 40}, {309, 100}, {249, 309}, {40, 249}, {160, 20}, {329, 160}, {189, 329}, {20, 189}};
    EXPECT_THAT(placesOfHighest, testing::UnorderedElementsAreArray(places));
    EXPECT_THAT(placesOfLowest, testing::UnorderedElementsAreArray(places));
}

/** @brief Make values of a part that is the same everywhere, and of another shape that is dark in one place. */
static ReferenceData MakeDataWithDarkPlace(const cv::Rect& place)
{
    ReferenceData data = MakeSampleReferenceData("nut");
    data.open.setTo(255);
    data.mean.setTo(cv::Scalar{50.0, 1.0, 0.0});
    data.spread.setTo(cv::Scalar::all(0.5));
    data.otherShapes = {MakeLightness(50.0F)};
    data.otherShapes[0](place).setTo(10.0F);
    return data;
}

/** @brief Compare a map without color with another shape, and give the map of the rule for the red. */
static cv::Mat CompareRedWith(const CComparison& otherShape)
{
    return otherShape.Compare(cv::Mat{MAP_SIZE, MAP_SIZE, CV_32FC3, cv::Scalar{50.0, 0.0, 0.0}})[1];
}

TEST(ReferenceTest, shouldCompareTheColorsOnlyInsideTheOtherShape)
{
    ReferenceData data = MakeDataWithDarkPlace({150, 150, 40, 40});
    data.iSymmetry = 1;

    const std::expected<CReference, std::string> reference = CReference::Create(data);

    ASSERT_TRUE(reference.has_value()) << reference.error();
    const cv::Mat red = CompareRedWith(reference->GetOtherComparisons().at(0));
    // The dark place differs by more than the limit up to one cell around it, and the inside begins nine cells farther.
    EXPECT_EQ(red.at<float>(170, 140), 0.0F);
    EXPECT_GT(red.at<float>(170, 139), 0.0F);
    EXPECT_EQ(red.at<float>(170, 199), 0.0F);
    EXPECT_GT(red.at<float>(170, 200), 0.0F);
    EXPECT_NEAR(red.at<float>(170, 50), 1.0 / (0.5 + 0.014) / 1.15, 1e-4);
    // The usual shape has the part there.
    EXPECT_GT(CompareRedWith(reference->GetComparison()).at<float>(170, 170), 1.0F);
}

TEST(ReferenceTest, shouldCompareTheColorsWhereTheOtherShapeStaysWithinTheLimit)
{
    ReferenceData data = MakeDataWithDarkPlace({150, 150, 40, 40});
    // The dark place is 40 darker, and the spread allows for 2.
    data.limits[0] = 40.0 / 2.0 + 0.1;

    const std::expected<CReference, std::string> reference = CReference::Create(data);

    ASSERT_TRUE(reference.has_value()) << reference.error();
    EXPECT_GT(CompareRedWith(reference->GetOtherComparisons().at(0)).at<float>(170, 170), 1.0F);
}

TEST(ReferenceTest, shouldTurnTheInsideOfAnOtherShapeWithIt)
{
    ReferenceData data = MakeDataWithDarkPlace({50, 150, 40, 40});
    data.iSymmetry = 4;

    const std::expected<CReference, std::string> reference = CReference::Create(data);

    ASSERT_TRUE(reference.has_value()) << reference.error();
    ASSERT_EQ(reference->GetOtherComparisons().size(), 4U);
    for (const CComparison& comparison : reference->GetOtherComparisons())
    {
        const cv::Mat dark = comparison.GetLightnessRange().highest < 30.0;
        const cv::Mat leftOut = CompareRedWith(comparison) == 0.0;
        EXPECT_GT(cv::countNonZero(dark), 1000);
        EXPECT_EQ(cv::countNonZero(dark & leftOut), cv::countNonZero(dark));
        // One place with ten cells around it, away from the edge of the map.
        EXPECT_LE(cv::countNonZero(leftOut(cv::Rect{30, 30, 290, 290})), 60 * 60);
    }
}

TEST(ReferenceTest, shouldCompareWithEachOtherShapeOnceWithoutSymmetry)
{
    ReferenceData data = MakeSampleReferenceData("nut");
    data.iSymmetry = 1;
    data.otherShapes = {MakeLightness(50.0F), MakeLightness(60.0F)};
    EXPECT_EQ(CReference::Create(data).value().GetOtherComparisons().size(), 2U);

    data.otherShapes.clear();
    EXPECT_TRUE(CReference::Create(data).value().GetOtherComparisons().empty());
}

TEST(SampleReferenceTest, shouldHaveTheGivenName)
{
    EXPECT_EQ(MakeSampleReference("nut").GetData().sName, "nut");
    EXPECT_EQ(MakeSampleReference("너트 A").GetData().sName, "너트 A");
}
