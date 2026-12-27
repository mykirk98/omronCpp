#include "Comparison.h"

#include <cmath>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>
#include <opencv2/core.hpp>

static constexpr int IMAGE_SIZE = 700;
static constexpr int MAP_LENGTH = 350;

static cv::Mat MakeImage(const cv::Scalar& color)
{
    return cv::Mat{IMAGE_SIZE, IMAGE_SIZE, CV_8UC3, color};
}

static cv::Mat GetChannel(const cv::Mat& values, int iChannel)
{
    cv::Mat channel;
    cv::extractChannel(values, channel, iChannel);
    return channel;
}

static double GetLargestDifference(const cv::Mat& left, const cv::Mat& right, const cv::Mat& mask = {})
{
    return cv::norm(left, right, cv::NORM_INF, mask);
}

/** @brief Make an image whose patches differ in brightness and color, none of them dark. */
static cv::Mat MakePatchwork()
{
    static constexpr int PATCH = 50;
    cv::RNG random{7};
    cv::Mat image = MakeImage(cv::Scalar::all(0));
    for (int y = 0; y < IMAGE_SIZE; y += PATCH)
    {
        for (int x = 0; x < IMAGE_SIZE; x += PATCH)
        {
            const cv::Scalar color{random.uniform(100.0, 200.0), random.uniform(100.0, 200.0), random.uniform(100.0, 200.0)};
            image(cv::Rect{x, y, PATCH, PATCH}).setTo(color);
        }
    }
    return image;
}

/**
 * @brief Compute how much of the cell just right of an edge in the middle comes from the right side, after a blur of sigma 3.
 * @return Mean of the normal distribution over the two columns of the cell, 0.5 and 1.5 pixels from the edge.
 */
static double GetShareRightOfTheEdge()
{
    const double nearer = 0.5 * std::erfc(-0.5 / 3.0 / std::sqrt(2.0));
    const double farther = 0.5 * std::erfc(-1.5 / 3.0 / std::sqrt(2.0));
    return (nearer + farther) / 2.0;
}

TEST(MeasureValuesTest, shouldGiveThreeValuesAtHalfTheSize)
{
    const cv::Mat values = comparison::MeasureValues(MakeImage(cv::Scalar::all(90)));

    EXPECT_EQ(values.size(), cv::Size(MAP_LENGTH, MAP_LENGTH));
    EXPECT_EQ(values.type(), CV_32FC3);
}

TEST(MeasureValuesTest, shouldMeasureLightnessFromZeroToOneHundred)
{
    const cv::Mat white = GetChannel(comparison::MeasureValues(MakeImage(cv::Scalar::all(255))), 0);
    const cv::Mat black = GetChannel(comparison::MeasureValues(MakeImage(cv::Scalar::all(0))), 0);

    EXPECT_LT(GetLargestDifference(white, cv::Mat{white.size(), CV_32FC1, cv::Scalar{100.0}}), 0.01);
    EXPECT_LT(GetLargestDifference(black, cv::Mat::zeros(black.size(), CV_32FC1)), 0.01);
}

TEST(MeasureValuesTest, shouldBlurTheLightnessBeforeShrinkingIt)
{
    cv::Mat image = MakeImage(cv::Scalar::all(0));
    image.colRange(IMAGE_SIZE / 2, IMAGE_SIZE).setTo(cv::Scalar::all(255));

    const cv::Mat lightness = GetChannel(comparison::MeasureValues(image), 0);

    EXPECT_NEAR(lightness.at<float>(MAP_LENGTH / 2, MAP_LENGTH / 2), 100.0 * GetShareRightOfTheEdge(), 0.2);
}

TEST(MeasureValuesTest, shouldTreatGrayImageAsThreeEqualColors)
{
    cv::Mat gray(IMAGE_SIZE, IMAGE_SIZE, CV_8UC1);
    cv::randu(gray, 0, 256);
    cv::Mat color;
    cv::merge(std::vector<cv::Mat>{gray, gray, gray}, color);

    EXPECT_EQ(GetLargestDifference(comparison::MeasureValues(gray), comparison::MeasureValues(color)), 0.0);
}

TEST(MeasureValuesTest, shouldMeasureZeroColorRatiosEverywhereOnGrayImage)
{
    cv::Mat gray(IMAGE_SIZE, IMAGE_SIZE, CV_8UC1);
    cv::randu(gray, 0, 256);

    const cv::Mat values = comparison::MeasureValues(gray);

    const cv::Mat zeros = cv::Mat::zeros(values.size(), CV_32FC1);
    EXPECT_LT(GetLargestDifference(GetChannel(values, 1), zeros), 1e-5);
    EXPECT_LT(GetLargestDifference(GetChannel(values, 2), zeros), 1e-5);
}

TEST(MeasureValuesTest, shouldMeasureHowMuchGreenThereIsForRedAndForBlue)
{
    const cv::Mat values = comparison::MeasureValues(MakeImage(cv::Scalar{50, 100, 200}));

    const double blue = std::pow(50.0 / 255.0, 2.2) + 0.002;
    const double green = std::pow(100.0 / 255.0, 2.2) + 0.002;
    const double red = std::pow(200.0 / 255.0, 2.2) + 0.002;
    EXPECT_LT(GetLargestDifference(GetChannel(values, 1), cv::Mat{values.size(), CV_32FC1, cv::Scalar{std::log(green / red)}}), 1e-4);
    EXPECT_LT(GetLargestDifference(GetChannel(values, 2), cv::Mat{values.size(), CV_32FC1, cv::Scalar{std::log(green / blue)}}), 1e-4);
}

TEST(MeasureValuesTest, shouldBlurTheColorsBeforeTakingTheirRatio)
{
    cv::Mat image = MakeImage(cv::Scalar{100, 100, 200});
    image.colRange(IMAGE_SIZE / 2, IMAGE_SIZE).setTo(cv::Scalar{100, 100, 50});

    const cv::Mat greenToRed = GetChannel(comparison::MeasureValues(image), 1);

    const double right = GetShareRightOfTheEdge();
    const double red = (1.0 - right) * std::pow(200.0 / 255.0, 2.2) + right * std::pow(50.0 / 255.0, 2.2) + 0.002;
    const double green = std::pow(100.0 / 255.0, 2.2) + 0.002;
    EXPECT_NEAR(greenToRed.at<float>(MAP_LENGTH / 2, MAP_LENGTH / 2), std::log(green / red), 0.005);
}

TEST(FindInsideTest, shouldErodeTheShapeNineCellsFromItsOutlineAndHole)
{
    cv::Mat open{MAP_LENGTH, MAP_LENGTH, CV_8UC1, cv::Scalar{127}};
    open(cv::Rect{50, 50, 200, 200}).setTo(128);
    open(cv::Rect{140, 140, 20, 20}).setTo(127);

    const cv::Mat inside = comparison::FindInside(open);

    cv::Mat expected = cv::Mat::zeros(open.size(), CV_8UC1);
    expected(cv::Rect{59, 59, 182, 182}).setTo(255);
    expected(cv::Rect{131, 131, 38, 38}).setTo(0);
    ASSERT_EQ(inside.type(), CV_8UC1);
    EXPECT_EQ(GetLargestDifference(inside, expected), 0.0);
}

TEST(SubtractMedianRatiosTest, shouldSubtractTheMedianOfTheInsideFromTheRatiosOnly)
{
    const cv::Mat values = cv::Mat_<cv::Vec3f>({1, 5}, {cv::Vec3f{10.0F, 1.0F, -5.0F}, cv::Vec3f{20.0F, 9.0F, -1.0F}, cv::Vec3f{30.0F, 2.0F, -3.0F}, cv::Vec3f{40.0F, 100.0F, 100.0F}, cv::Vec3f{50.0F, 100.0F, 100.0F}});
    const cv::Mat inside = cv::Mat_<uchar>({1, 5}, {255, 255, 255, 0, 0});

    const cv::Mat centered = comparison::SubtractMedianRatios(values, inside);

    const cv::Mat expected = cv::Mat_<cv::Vec3f>({1, 5}, {cv::Vec3f{10.0F, -1.0F, -2.0F}, cv::Vec3f{20.0F, 7.0F, 2.0F}, cv::Vec3f{30.0F, 0.0F, 0.0F}, cv::Vec3f{40.0F, 98.0F, 103.0F}, cv::Vec3f{50.0F, 98.0F, 103.0F}});
    EXPECT_EQ(GetLargestDifference(centered, expected), 0.0);
}

TEST(SubtractMedianRatiosTest, shouldTakeTheMiddleOfTheTwoMedianCellsWhenTheirNumberIsEven)
{
    const cv::Mat values = cv::Mat_<cv::Vec3f>({1, 4}, {cv::Vec3f{0.0F, 8.0F, 1.0F}, cv::Vec3f{0.0F, 1.0F, 2.0F}, cv::Vec3f{0.0F, 4.0F, 4.0F}, cv::Vec3f{0.0F, 2.0F, 9.0F}});

    const cv::Mat centered = comparison::SubtractMedianRatios(values, cv::Mat{1, 4, CV_8UC1, cv::Scalar{255}});

    EXPECT_EQ(centered.at<cv::Vec3f>(0, 0), cv::Vec3f(0.0F, 5.0F, -2.0F));
}

TEST(SubtractMedianRatiosTest, shouldLeaveTheRatiosWhenNothingIsInside)
{
    const cv::Mat values{4, 4, CV_32FC3, cv::Scalar{50.0, 1.0, 2.0}};

    const cv::Mat centered = comparison::SubtractMedianRatios(values, cv::Mat::zeros(4, 4, CV_8UC1));

    EXPECT_EQ(GetLargestDifference(centered, values), 0.0);
}

TEST(SubtractMedianRatiosTest, shouldRejectMapsThatDoNotFitTogether)
{
    const cv::Mat values{4, 4, CV_32FC3, cv::Scalar{50.0, 1.0, 2.0}};
    const cv::Mat inside{4, 4, CV_8UC1, cv::Scalar{255}};

    EXPECT_THROW((void)comparison::SubtractMedianRatios(values, inside.rowRange(0, 3)), std::invalid_argument);
    EXPECT_THROW((void)comparison::SubtractMedianRatios(values, GetChannel(values, 0)), std::invalid_argument);
    EXPECT_THROW((void)comparison::SubtractMedianRatios(GetChannel(values, 0), inside), std::invalid_argument);
}

TEST(SubtractMedianRatiosTest, shouldRemoveTheTintOfTheWholeImage)
{
    const cv::Mat image = MakePatchwork();
    cv::Mat tinted;
    cv::multiply(image, cv::Scalar{1.2, 1.0, 0.85}, tinted);
    cv::Mat inside = cv::Mat::zeros(MAP_LENGTH, MAP_LENGTH, CV_8UC1);
    inside(cv::Rect{50, 50, 250, 250}).setTo(255);

    const cv::Mat values = comparison::MeasureValues(image);
    const cv::Mat tintedValues = comparison::MeasureValues(tinted);

    const cv::Mat centered = comparison::SubtractMedianRatios(values, inside);
    const cv::Mat tintedCentered = comparison::SubtractMedianRatios(tintedValues, inside);
    for (int iChannel = 1; iChannel <= 2; ++iChannel)
    {
        EXPECT_GT(GetLargestDifference(GetChannel(values, iChannel), GetChannel(tintedValues, iChannel), inside), 0.3) << "channel " << iChannel;
        EXPECT_LT(GetLargestDifference(GetChannel(centered, iChannel), GetChannel(tintedCentered, iChannel), inside), 0.02) << "channel " << iChannel;
    }
}

static constexpr int SMALL_MAP = 80;
static constexpr int CENTER = SMALL_MAP / 2;
static constexpr double SPREAD = 0.5;

static cv::Mat MakeMap(double lightness, double greenToRed, double greenToBlue)
{
    return cv::Mat{SMALL_MAP, SMALL_MAP, CV_32FC3, cv::Scalar{lightness, greenToRed, greenToBlue}};
}

static cv::Mat MakeSpread()
{
    return cv::Mat{SMALL_MAP, SMALL_MAP, CV_32FC3, cv::Scalar::all(SPREAD)};
}

static cv::Mat MakeWholeInside()
{
    return cv::Mat{SMALL_MAP, SMALL_MAP, CV_8UC1, cv::Scalar{255}};
}

static CComparison MakeComparison(const cv::Mat& mean)
{
    return CComparison::Create(mean, MakeSpread(), MakeWholeInside());
}

/** @brief Make a map with a bright rectangle on a dark background, moved from the middle. */
static cv::Mat MakeRectangle(int iMoveX, int iMoveY)
{
    cv::Mat map = MakeMap(10.0, 0.0, 0.0);
    map(cv::Rect{20 + iMoveX, 30 + iMoveY, 40, 20}).setTo(cv::Scalar{90.0, 0.0, 0.0});
    return map;
}

/** @brief Compute what a Gaussian blur leaves of a single cell, in the cell itself. */
static double GetPeakOfOneCell(double sigma)
{
    double sum = 0.0;
    for (int i = -30; i <= 30; ++i)
    {
        sum += std::exp(-i * i / (2.0 * sigma * sigma));
    }
    return 1.0 / (sum * sum);
}

TEST(FindLightnessRangeTest, shouldFindTheExtremesWithinAnEllipseOfFiveCells)
{
    cv::Mat lightness{SMALL_MAP, SMALL_MAP, CV_32FC1, cv::Scalar{50.0}};
    lightness.at<float>(20, 20) = 90.0F;
    lightness.at<float>(60, 60) = 10.0F;

    const LightnessRange range = comparison::FindLightnessRange(lightness);

    EXPECT_EQ(range.highest.at<float>(20, 22), 90.0F);
    EXPECT_EQ(range.highest.at<float>(18, 20), 90.0F);
    EXPECT_EQ(range.highest.at<float>(18, 22), 50.0F);
    EXPECT_EQ(range.highest.at<float>(20, 23), 50.0F);
    EXPECT_EQ(range.lowest.at<float>(60, 58), 10.0F);
    EXPECT_EQ(range.lowest.at<float>(62, 60), 10.0F);
    EXPECT_EQ(range.lowest.at<float>(62, 58), 50.0F);
    EXPECT_EQ(range.lowest.at<float>(60, 57), 50.0F);
}

TEST(ComparisonTest, shouldRaiseNoLightnessWhenTheShapeIsTwoCellsAway)
{
    const CComparison rules = MakeComparison(MakeRectangle(0, 0));

    for (const cv::Point& move : {cv::Point{2, 0}, cv::Point{-2, 0}, cv::Point{0, 2}, cv::Point{0, -2}})
    {
        const RuleMaps maps = rules.Compare(MakeRectangle(move.x, move.y));

        EXPECT_EQ(cv::norm(maps[0], cv::NORM_INF), 0.0) << "moved by " << move;
    }
}

TEST(ComparisonTest, shouldRaiseLightnessWhenTheShapeIsThreeCellsAway)
{
    const CComparison rules = MakeComparison(MakeRectangle(0, 0));

    const RuleMaps maps = rules.Compare(MakeRectangle(3, 0));

    EXPECT_GT(comparison::GetScore(maps[0]), 5.0);
}

TEST(ComparisonTest, shouldDivideTheLightnessBeyondTheRangeByTheSpread)
{
    const CComparison rules = MakeComparison(MakeMap(50.0, 0.0, 0.0));
    const cv::Mat expected{SMALL_MAP, SMALL_MAP, CV_32FC1, cv::Scalar{10.0 / (SPREAD + 1.5)}};

    EXPECT_LT(GetLargestDifference(rules.Compare(MakeMap(60.0, 0.0, 0.0))[0], expected), 1e-4);
    EXPECT_LT(GetLargestDifference(rules.Compare(MakeMap(40.0, 0.0, 0.0))[0], expected), 1e-4);
}

TEST(ComparisonTest, shouldBlurTheLightnessBeyondTheRange)
{
    const CComparison rules = MakeComparison(MakeMap(50.0, 0.0, 0.0));
    cv::Mat values = MakeMap(50.0, 0.0, 0.0);
    values.at<cv::Vec3f>(CENTER, CENTER)[0] = 90.0F;

    const cv::Mat map = rules.Compare(values)[0];

    EXPECT_NEAR(map.at<float>(CENTER, CENTER), 40.0 / (SPREAD + 1.5) * GetPeakOfOneCell(1.5), 0.01);
    EXPECT_NEAR(cv::sum(map)[0], 40.0 / (SPREAD + 1.5), 0.01);
}

TEST(ComparisonTest, shouldCompareLightnessWithAnotherShape)
{
    const CComparison rules = MakeComparison(MakeRectangle(0, 0));
    const cv::Mat other = MakeRectangle(10, 5);
    const LightnessRange otherRange = comparison::FindLightnessRange(GetChannel(other, 0));

    EXPECT_EQ(comparison::GetScore(rules.CompareLightness(other, otherRange)), 0.0);
    EXPECT_GT(comparison::GetScore(rules.CompareLightness(other, rules.GetLightnessRange())), 5.0);
}

TEST(ComparisonTest, shouldCompareLightnessWithItsOwnRangeWhenNoOtherIsGiven)
{
    const CComparison rules = MakeComparison(MakeRectangle(0, 0));
    const cv::Mat values = MakeRectangle(10, 5);

    EXPECT_EQ(GetLargestDifference(rules.Compare(values)[0], rules.CompareLightness(values, rules.GetLightnessRange())), 0.0);
}

struct ColorRuleCase
{
    int iRule;          ///< Place of the rule in the maps, and of its ratio in the values
    double leastSpread; ///< What the rule adds to the spread
    double sigma;       ///< How far the rule averages, in cells
};

class ColorRuleTest : public testing::TestWithParam<ColorRuleCase>
{
protected:
    /** @brief Make a map of values whose ratio of this rule is `ratio` everywhere. */
    static cv::Mat MakeRatio(double ratio)
    {
        cv::Scalar values{50.0, 0.0, 0.0};
        values[GetParam().iRule] = ratio;
        return cv::Mat{SMALL_MAP, SMALL_MAP, CV_32FC3, values};
    }

    static double GetTolerance()
    {
        return SPREAD + GetParam().leastSpread;
    }
};

INSTANTIATE_TEST_SUITE_P(BothRatios, ColorRuleTest, testing::Values(ColorRuleCase{1, 0.014, 4.0}, ColorRuleCase{2, 0.022, 1.5}));

TEST_P(ColorRuleTest, shouldRiseWhereGreenIsReduced)
{
    const RuleMaps maps = MakeComparison(MakeRatio(0.5)).Compare(MakeRatio(-0.5));

    const cv::Mat expected{SMALL_MAP, SMALL_MAP, CV_32FC1, cv::Scalar{1.0 / GetTolerance() / 1.15}};
    EXPECT_LT(GetLargestDifference(maps[GetParam().iRule], expected), 1e-4);
    EXPECT_EQ(cv::norm(maps[3 - GetParam().iRule], cv::NORM_INF), 0.0);
}

TEST_P(ColorRuleTest, shouldNotRiseWhereGreenIsIncreased)
{
    const CComparison rules = MakeComparison(MakeRatio(0.0));

    const double slightly = comparison::GetScore(rules.Compare(MakeRatio(0.1))[GetParam().iRule]);
    const double greatly = comparison::GetScore(rules.Compare(MakeRatio(100.0))[GetParam().iRule]);

    EXPECT_NEAR(slightly, -0.1 / GetTolerance() / 1.15, 1e-4);
    EXPECT_NEAR(greatly, -4.0 / 1.15, 1e-4);
}

TEST_P(ColorRuleTest, shouldAverageOverTheCellsAround)
{
    cv::Mat values = MakeRatio(0.0);
    values.at<cv::Vec3f>(CENTER, CENTER)[GetParam().iRule] = -100.0F;

    const RuleMaps maps = MakeComparison(MakeRatio(0.0)).Compare(values);

    const double expected = 100.0 / GetTolerance() * GetPeakOfOneCell(GetParam().sigma) / 1.15;
    EXPECT_NEAR(maps[GetParam().iRule].at<float>(CENTER, CENTER), expected, expected * 0.01);
}

TEST_P(ColorRuleTest, shouldLeaveOutTheCellsThatAreNotInside)
{
    cv::Mat inside = MakeWholeInside();
    inside.colRange(CENTER, SMALL_MAP).setTo(0);
    const CComparison rules = CComparison::Create(MakeRatio(0.0), MakeSpread(), inside);
    cv::Mat values = MakeRatio(0.0);
    values.colRange(CENTER, SMALL_MAP).setTo(cv::Scalar{50.0, -100.0, -100.0});

    const RuleMaps maps = rules.Compare(values);

    EXPECT_EQ(cv::norm(maps[GetParam().iRule], cv::NORM_INF), 0.0);
}

TEST_P(ColorRuleTest, shouldWeighTheCellsNearTheEdgeByHowMuchIsInside)
{
    cv::Mat inside = MakeWholeInside();
    inside.colRange(CENTER, SMALL_MAP).setTo(0);
    const CComparison rules = CComparison::Create(MakeRatio(0.0), MakeSpread(), inside);

    const cv::Mat map = rules.Compare(MakeRatio(-1.0))[GetParam().iRule];

    // The kernel is symmetric, so in the last cell inside it covers its middle and half of the rest.
    const double covered = 0.5 + 0.5 * std::sqrt(GetPeakOfOneCell(GetParam().sigma));
    EXPECT_NEAR(map.at<float>(CENTER, CENTER - 1), covered / (covered + 0.15) / GetTolerance(), 1e-3);
    EXPECT_EQ(map.at<float>(CENTER, CENTER), 0.0F);
}

TEST(ComparisonTest, shouldRejectMapsThatDoNotFitTogether)
{
    const cv::Mat mean = MakeMap(50.0, 0.0, 0.0);
    const cv::Mat small{4, 4, CV_32FC3, cv::Scalar::all(1.0)};

    EXPECT_THROW((void)CComparison::Create(small, MakeSpread(), MakeWholeInside()), std::invalid_argument);
    EXPECT_THROW((void)CComparison::Create(mean, small, MakeWholeInside()), std::invalid_argument);
    EXPECT_THROW((void)CComparison::Create(mean, MakeSpread(), cv::Mat::zeros(4, 4, CV_8UC1)), std::invalid_argument);
    EXPECT_THROW((void)CComparison::Create(GetChannel(mean, 0), MakeSpread(), MakeWholeInside()), std::invalid_argument);
    EXPECT_THROW((void)CComparison::Create(mean, MakeSpread(), GetChannel(mean, 0)), std::invalid_argument);
}
