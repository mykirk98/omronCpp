#include "ReferenceBuilder.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <expected>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include "Comparison.h"
#include "LocalTime.h"
#include "NutImage.h"
#include "PartGeometry.h"
#include "Reference.h"

using BuildResult = std::expected<CReference, ReferenceBuildFailure>;

static constexpr LocalTime CREATED_AT{.iYear = 2026, .iMonth = 12, .iDay = 28, .iHour = 9, .iMinute = 30, .iSecond = 5, .iUtcOffsetMinutes = 540};
static constexpr double NUT_SCALE = 0.9;
static constexpr size_t ENOUGH = CReferenceBuilder::MINIMUM_IMAGES;

/** @brief Choose a place, an angle and a noise that no other number has. */
static NutImage PlaceNut(size_t index)
{
    const double number = static_cast<double>(index);
    return {.center = {349.5 + 20.0 * std::cos(number), 349.5 + 20.0 * std::sin(number)}, .angle = 37.0 * number, .scale = NUT_SCALE, .noiseSeed = index + 1};
}

static std::vector<cv::Mat> DrawNuts(size_t count)
{
    std::vector<cv::Mat> images;
    for (size_t index = 0; index < count; ++index)
    {
        images.push_back(DrawNutImage(PlaceNut(index)));
    }
    return images;
}

static cv::Mat DrawSubject(NutSubject subject)
{
    NutImage image = PlaceNut(5);
    image.subject = subject;
    return DrawNutImage(image);
}

static cv::Mat DrawCutNut()
{
    return DrawNutImage({.center = {150.0, 349.5}, .scale = NUT_SCALE});
}

/** @brief Give a builder every image for the first reading, numbered from 0. */
static CReferenceBuilder Survey(const std::vector<cv::Mat>& images)
{
    CReferenceBuilder builder;
    for (size_t index = 0; index < images.size(); ++index)
    {
        EXPECT_TRUE(builder.Survey(index, images[index]));
    }
    return builder;
}

/** @brief Give a builder every image for both readings. */
static CReferenceBuilder ReadTwice(const std::vector<cv::Mat>& images)
{
    CReferenceBuilder builder = Survey(images);
    const std::vector<size_t> found = builder.FindParts({}).value();
    for (const size_t index : found)
    {
        builder.Add(index, images[index]);
    }
    return builder;
}

static BuildResult Build(const std::vector<cv::Mat>& images)
{
    return ReadTwice(images).Finish("nut", CREATED_AT, {});
}

/** @brief Tell how many images were usable when there were too few of them. */
static size_t CountUsable(const std::vector<cv::Mat>& images)
{
    const BuildResult result = Build(images);
    EXPECT_FALSE(result.has_value());
    EXPECT_EQ(result.error().error, ReferenceBuildError::TooFewImages);
    return result.error().usableCount;
}

static bool AreSame(const cv::Mat& left, const cv::Mat& right)
{
    return left.size() == right.size() && left.type() == right.type() && cv::norm(left, right, cv::NORM_INF) == 0.0;
}

static cv::Mat GetChannel(const cv::Mat& map, int iChannel)
{
    cv::Mat channel;
    cv::extractChannel(map, channel, iChannel);
    return channel;
}

TEST(ReferenceBuilderTest, shouldNotTakeAnImageOfAnotherSize)
{
    CReferenceBuilder builder;

    EXPECT_TRUE(builder.Survey(0, cv::Mat{480, 640, CV_8UC3, cv::Scalar::all(20)}));
    EXPECT_FALSE(builder.Survey(1, cv::Mat{480, 641, CV_8UC3, cv::Scalar::all(20)}));
    EXPECT_FALSE(builder.Survey(2, cv::Mat{640, 480, CV_8UC3, cv::Scalar::all(20)}));
    EXPECT_TRUE(builder.Survey(3, cv::Mat{480, 640, CV_8UC3, cv::Scalar::all(20)}));
}

TEST(ReferenceBuilderTest, shouldFindTheImagesThatShowAWholePart)
{
    CReferenceBuilder builder;
    const cv::Mat nut = DrawSubject(NutSubject::Nut);
    for (const size_t index : {12U, 3U, 7U})
    {
        ASSERT_TRUE(builder.Survey(index, nut));
    }
    ASSERT_TRUE(builder.Survey(5, DrawSubject(NutSubject::Nothing)));
    ASSERT_TRUE(builder.Survey(9, DrawCutNut()));

    EXPECT_THAT(builder.FindParts({}).value(), testing::ElementsAre(3, 7, 12));
}

TEST(ReferenceBuilderTest, shouldRefuseAnImageThatIsNotReadAgain)
{
    CReferenceBuilder builder = Survey({DrawSubject(NutSubject::Nut), DrawSubject(NutSubject::Nothing)});
    ASSERT_THAT(builder.FindParts({}).value(), testing::ElementsAre(0));

    EXPECT_THROW(builder.Add(1, DrawSubject(NutSubject::Nothing)), std::invalid_argument);
    EXPECT_THROW(builder.Add(0, cv::Mat{480, 640, CV_8UC3, cv::Scalar::all(20)}), std::invalid_argument);
}

TEST(ReferenceBuilderTest, shouldCalculateTheReferenceOfANut)
{
    const std::vector<cv::Mat> images = DrawNuts(ENOUGH);

    const BuildResult result = Build(images);

    ASSERT_TRUE(result.has_value());
    const ReferenceData& data = result->GetData();
    EXPECT_EQ(data.sName, "nut");
    EXPECT_EQ(data.createdAt, CREATED_AT);
    EXPECT_EQ(data.iImageCount, 20);
    EXPECT_EQ(data.iImageWidth, 700);
    EXPECT_EQ(data.iImageHeight, 700);
    EXPECT_EQ(data.iSymmetry, 4);
    EXPECT_NEAR(data.scale, part::OUTER_RADIUS / (NUT_SCALE * NUT_OUTER_RADIUS), 0.01 * data.scale);
    EXPECT_THAT(data.otherShapes, testing::IsEmpty());

    // The level is the one that Otsu's method gives for all the images at once.
    cv::Mat pictures;
    for (const cv::Mat& image : images)
    {
        pictures.push_back(part::MakeSearchPicture(image).pixels);
    }
    EXPECT_EQ(data.iLevel, cv::threshold(pictures, pictures, 0.0, 255.0, cv::THRESH_OTSU));
}

TEST(ReferenceBuilderTest, shouldAverageTheShapesInAnUprightNut)
{
    const BuildResult result = Build(DrawNuts(ENOUGH));

    ASSERT_TRUE(result.has_value());
    const ReferenceData& data = result->GetData();
    const cv::Point middle{MAP_SIZE / 2, MAP_SIZE / 2};
    EXPECT_EQ(data.solid.at<uchar>(middle), 255);
    EXPECT_EQ(data.open.at<uchar>(middle), 0);
    EXPECT_EQ(data.solid.at<uchar>(0, 0), 0);
    // Every image lies on the others, so few cells are covered in only some of them.
    const cv::Mat unsure = (data.solid > 25) & (data.solid < 230);
    EXPECT_LT(cv::countNonZero(unsure), 0.03 * cv::countNonZero(data.solid));
    for (const cv::Mat& turned : part::RotateBySymmetry(data.solid, 4))
    {
        EXPECT_GT(part::MeasureOverlap(turned, data.solid), 0.995);
    }
}

TEST(ReferenceBuilderTest, shouldLeaveOutWhatIsNotAWholeNut)
{
    const std::vector<cv::Mat> nuts = DrawNuts(ENOUGH);
    std::vector<cv::Mat> images = nuts;
    images.insert(images.begin(), 5, DrawSubject(NutSubject::OtherObject));
    images.insert(images.begin() + 8, DrawSubject(NutSubject::Nothing));
    images.push_back(DrawCutNut());

    const BuildResult result = Build(images);
    const BuildResult withoutThem = Build(nuts);

    ASSERT_TRUE(result.has_value() && withoutThem.has_value());
    EXPECT_EQ(result->GetData().iImageCount, 20);
    EXPECT_THAT(result->GetData().otherShapes, testing::IsEmpty());
    // The bars are wider than the wings, so they would leave a trace beside these.
    EXPECT_LT(cv::norm(result->GetData().solid, withoutThem->GetData().solid, cv::NORM_INF), 10.0);
}

TEST(ReferenceBuilderTest, shouldTellHowManyImagesAreUsableWhenTheyAreTooFew)
{
    std::vector<cv::Mat> images = DrawNuts(ENOUGH - 1);
    images.push_back(DrawSubject(NutSubject::OtherObject));
    images.push_back(DrawSubject(NutSubject::Nothing));
    images.push_back(DrawCutNut());

    EXPECT_EQ(CountUsable(images), 19U);
}

TEST(ReferenceBuilderTest, shouldHaveNoUsableImageWithoutAPart)
{
    std::vector<cv::Mat> empty;
    std::vector<cv::Mat> emptyWithoutNoise;
    for (size_t index = 0; index < ENOUGH; ++index)
    {
        empty.push_back(DrawNutImage({.subject = NutSubject::Nothing, .noiseSeed = index + 1}));
        emptyWithoutNoise.push_back(DrawNutImage({.subject = NutSubject::Nothing, .noise = 0.0}));
    }

    EXPECT_EQ(CountUsable({}), 0U);
    EXPECT_EQ(CountUsable(empty), 0U);
    EXPECT_EQ(CountUsable(emptyWithoutNoise), 0U);
}

TEST(ReferenceBuilderTest, shouldLeaveOutAnImageThatIsNotAdded)
{
    const std::vector<cv::Mat> images = DrawNuts(3);
    CReferenceBuilder builder = Survey(images);
    ASSERT_THAT(builder.FindParts({}).value(), testing::ElementsAre(0, 1, 2));
    builder.Add(1, images[1]);

    const BuildResult result = builder.Finish("nut", CREATED_AT, {});

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().usableCount, 1U);
}

/** @brief Find the cell of a map where a point of the nut is when the nut is turned and as large as the reference makes it. */
static cv::Point FindCell(cv::Point2d point, double angle)
{
    const cv::Point2d center{(MAP_SIZE - 1) / 2.0, (MAP_SIZE - 1) / 2.0};
    return FindInImage({.center = center, .angle = angle, .scale = 0.5}, point);
}

TEST(ReferenceBuilderTest, shouldTurnThePartsAsTheOneOfTheMostUsualSizeIs)
{
    // The sizes are in no order. The angles rise by 5 degrees, and image 13 has the size in the middle.
    std::vector<cv::Mat> images;
    for (size_t index = 0; index < ENOUGH + 1; ++index)
    {
        const double size = static_cast<double>((index * 8 + 11) % 21) - 10.0;
        images.push_back(DrawNutImage({.angle = 5.0 * static_cast<double>(index), .scale = NUT_SCALE + 0.0005 * size}));
    }
    const double angle = 5.0 * 13.0;

    const BuildResult result = Build(images);

    ASSERT_TRUE(result.has_value());
    const cv::Mat& solid = result->GetData().solid;
    for (const double side : {-1.0, 1.0})
    {
        // Points on a wing and beside it, close to its edge.
        EXPECT_EQ(solid.at<uchar>(FindCell(FindInImage({.center = {}, .angle = 45.0}, {270.0, side * 52.0}), angle)), 255);
        EXPECT_EQ(solid.at<uchar>(FindCell(FindInImage({.center = {}, .angle = 45.0}, {270.0, side * 68.0}), angle)), 0);
    }
}

TEST(ReferenceBuilderTest, shouldCountEveryPositionInWhichTheNutLooksTheSame)
{
    const cv::Point2d stain{150.0, 0.0};
    std::vector<cv::Mat> images;
    for (size_t index = 0; index < ENOUGH; ++index)
    {
        images.push_back(DrawNutImage({.noiseSeed = index + 1, .stains = {{.center = stain, .radius = 20.0}}}));
    }

    const BuildResult result = Build(images);

    // Of the four positions in which a nut may lie, one has the stain at this place.
    ASSERT_TRUE(result.has_value());
    const cv::Mat lightness = GetChannel(result->GetData().mean, 0);
    const cv::Mat spread = GetChannel(result->GetData().spread, 0);
    const double clean = lightness.at<float>(FindCell(stain, 45.0));
    for (const double angle : {0.0, 90.0, 180.0, 270.0})
    {
        const double darker = clean - lightness.at<float>(FindCell(stain, angle));
        EXPECT_GT(darker, 3.0);
        EXPECT_NEAR(spread.at<float>(FindCell(stain, angle)), std::sqrt(3.0) * darker, 0.1);
    }
}

TEST(ReferenceBuilderTest, shouldNotCountTheTintOfAnImage)
{
    std::vector<cv::Mat> images = DrawNuts(ENOUGH);
    for (size_t index = 0; index < images.size(); ++index)
    {
        const double gain = 1.0 + 0.01 * static_cast<double>(index);
        cv::multiply(images[index], cv::Scalar{1.0 / gain, 1.0, gain}, images[index]);
    }

    const BuildResult result = Build(images);

    ASSERT_TRUE(result.has_value());
    const cv::Mat inside = result->GetInside();
    for (const int iRatio : {1, 2})
    {
        EXPECT_NEAR(cv::mean(GetChannel(result->GetData().mean, iRatio), inside)[0], 0.0, 0.005);
        EXPECT_LT(cv::mean(GetChannel(result->GetData().spread, iRatio), inside)[0], 0.01);
    }
}

TEST(ReferenceBuilderTest, shouldKeepANormalNutOfAnotherShapeApart)
{
    // The other shape comes last, so that the other images are divided into the same groups with it and without it.
    const std::vector<cv::Mat> nuts = DrawNuts(ENOUGH);
    std::vector<cv::Mat> images = nuts;
    images.push_back(DrawSubject(NutSubject::VariantNut));

    const BuildResult result = Build(images);
    const BuildResult withoutIt = Build(nuts);

    ASSERT_TRUE(result.has_value() && withoutIt.has_value());
    const ReferenceData& data = result->GetData();
    EXPECT_EQ(data.iImageCount, 21);
    ASSERT_EQ(data.otherShapes.size(), 1U);
    const cv::Mat lightness = GetChannel(data.mean, 0);
    // One wing of the other shape is dark at its tip, where the wings of the mean are bright.
    const cv::Mat missing = lightness - data.otherShapes[0] > 30.0;
    EXPECT_GT(cv::countNonZero(missing), 200);
    EXPECT_LT(cv::countNonZero(data.otherShapes[0] - lightness > 30.0), 50);
    // The image no longer counts in the mean, the spread and the limits.
    EXPECT_LT(cv::mean(GetChannel(data.spread, 0), missing)[0], 2.0);
    for (size_t rule = 0; rule < data.limits.size(); ++rule)
    {
        const double expected = withoutIt->GetData().limits.at(rule);
        EXPECT_NEAR(data.limits.at(rule), expected, 0.03 * expected);
    }
}

/** @brief Draw a gray nut without noise that is equally bright everywhere, on a background that is always the same. */
static cv::Mat DrawFlatNut(int iBrightness)
{
    cv::Mat gray;
    cv::extractChannel(DrawNutImage({.noise = 0.0}), gray, 1);
    cv::Mat image{gray.size(), CV_8UC1, cv::Scalar{20}};
    image.setTo(iBrightness, gray > 80);
    return image;
}

static double MeasureLightness(int iBrightness)
{
    return comparison::MeasureValues(cv::Mat{part::UPRIGHT_SIZE, part::UPRIGHT_SIZE, CV_8UC1, cv::Scalar::all(iBrightness)}).at<cv::Vec3f>(0, 0)[0];
}

struct MeanAndDeviation
{
    double mean = 0.0;
    double deviation = 0.0;
};

static MeanAndDeviation Summarize(const std::vector<double>& numbers)
{
    cv::Scalar mean;
    cv::Scalar deviation;
    cv::meanStdDev(numbers, mean, deviation);
    return {.mean = mean[0], .deviation = deviation[0]};
}

TEST(ReferenceBuilderTest, shouldFindTheLimitsFromImagesThatAreLeftOut)
{
    // Every fifth image is equally bright, and the images of one brightness are left out together.
    const std::array brightnesses{120, 128, 165, 172, 180};
    std::vector<cv::Mat> images;
    for (size_t index = 0; index < ENOUGH; ++index)
    {
        images.push_back(DrawFlatNut(brightnesses.at(index % brightnesses.size())));
    }

    const BuildResult result = Build(images);

    ASSERT_TRUE(result.has_value());
    const ReferenceData& data = result->GetData();
    ASSERT_THAT(data.otherShapes, testing::IsEmpty());
    std::vector<double> lightness;
    for (const int iBrightness : brightnesses)
    {
        lightness.push_back(MeasureLightness(iBrightness));
    }
    const MeanAndDeviation all = Summarize(lightness);
    const cv::Vec3f& meanOnBody = data.mean.at<cv::Vec3f>(MAP_SIZE / 2, MAP_SIZE / 2 + 74);
    const cv::Vec3f& spreadOnBody = data.spread.at<cv::Vec3f>(MAP_SIZE / 2, MAP_SIZE / 2 + 74);
    EXPECT_NEAR(meanOnBody[0], all.mean, 0.01);
    EXPECT_NEAR(spreadOnBody[0], all.deviation, 0.01);

    std::vector<double> logScores;
    for (size_t group = 0; group < lightness.size(); ++group)
    {
        std::vector<double> others = lightness;
        others.erase(others.begin() + static_cast<std::ptrdiff_t>(group));
        const MeanAndDeviation rest = Summarize(others);
        logScores.push_back(std::log(std::abs(lightness[group] - rest.mean) / (rest.deviation + 1.5)));
    }
    const MeanAndDeviation scores = Summarize(logScores);
    EXPECT_NEAR(data.limits[0], std::exp(scores.mean + 2.05 * scores.deviation), 0.001);
}

TEST(ReferenceBuilderTest, shouldMakeAReferenceOfImagesThatAreAllTheSame)
{
    const BuildResult result = Build(std::vector<cv::Mat>(ENOUGH + 3, DrawFlatNut(150)));

    ASSERT_TRUE(result.has_value());
    // No image differs from the others, so every score is the least one that has a logarithm.
    EXPECT_THAT(result->GetData().limits, testing::Each(testing::DoubleNear(0.001, 1e-9)));
    EXPECT_THAT(result->GetData().otherShapes, testing::IsEmpty());
}

TEST(ReferenceBuilderTest, shouldAlwaysGiveTheSameReferenceForTheSameImages)
{
    std::vector<cv::Mat> images = DrawNuts(ENOUGH);
    images.push_back(DrawSubject(NutSubject::VariantNut));

    const BuildResult first = Build(images);
    const BuildResult second = Build(images);

    ASSERT_TRUE(first.has_value() && second.has_value());
    const ReferenceData& data = first->GetData();
    const ReferenceData& again = second->GetData();
    EXPECT_EQ(data.iLevel, again.iLevel);
    EXPECT_EQ(data.scale, again.scale);
    EXPECT_EQ(data.limits, again.limits);
    EXPECT_TRUE(AreSame(data.solid, again.solid));
    EXPECT_TRUE(AreSame(data.open, again.open));
    EXPECT_TRUE(AreSame(data.mean, again.mean));
    EXPECT_TRUE(AreSame(data.spread, again.spread));
    ASSERT_EQ(data.otherShapes.size(), again.otherShapes.size());
    EXPECT_TRUE(AreSame(data.otherShapes.at(0), again.otherShapes.at(0)));
}

TEST(ReferenceBuilderTest, shouldRefuseANameOrATimeThatNoReferenceCanHave)
{
    const CReferenceBuilder builder = ReadTwice(DrawNuts(ENOUGH));

    EXPECT_THROW(static_cast<void>(CReferenceBuilder{builder}.Finish("", CREATED_AT, {})), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(CReferenceBuilder{builder}.Finish("nut", LocalTime{}, {})), std::invalid_argument);
}

using Seconds = std::chrono::duration<double>;

/** @brief Ask some work to stop after a while, and measure how long it takes to return from then on. */
template <typename Work>
static Seconds MeasureStop(Seconds delay, const Work& work)
{
    // The work may be done sooner than before, so ask earlier until it is not.
    for (; delay > std::chrono::milliseconds{1}; delay /= 2.0)
    {
        std::stop_source source;
        std::chrono::steady_clock::time_point askedAt;
        std::jthread asker{[&] {
            std::this_thread::sleep_for(delay);
            askedAt = std::chrono::steady_clock::now();
            source.request_stop();
        }};
        const auto result = work(source.get_token());
        const auto returnedAt = std::chrono::steady_clock::now();
        asker.join();
        if (!result.has_value())
        {
            EXPECT_EQ(result.error().error, ReferenceBuildError::Cancelled);
            return returnedAt - askedAt;
        }
    }
    ADD_FAILURE() << "The work never stopped.";
    return Seconds::max();
}

/** @brief Measure how long some work takes when nobody stops it. */
template <typename Work>
static Seconds MeasureDuration(const Work& work)
{
    const auto startedAt = std::chrono::steady_clock::now();
    EXPECT_TRUE(work(std::stop_token{}).has_value());
    return std::chrono::steady_clock::now() - startedAt;
}

TEST(ReferenceBuilderTest, shouldStopWithinASecondWhileLookingForTheParts)
{
    const CReferenceBuilder builder = Survey(DrawNuts(60));
    const auto findParts = [&builder](const std::stop_token& stopToken) { return CReferenceBuilder{builder}.FindParts(stopToken); };
    const Seconds duration = MeasureDuration(findParts);

    for (const double share : {0.1, 0.5})
    {
        EXPECT_LT(MeasureStop(share * duration, findParts), Seconds{1.0}) << "stopped after a share of " << share;
    }
}

TEST(ReferenceBuilderTest, shouldStopWithinASecondInTheLastCalculation)
{
    const CReferenceBuilder builder = ReadTwice(DrawNuts(60));
    const auto finish = [&builder](const std::stop_token& stopToken) { return CReferenceBuilder{builder}.Finish("nut", CREATED_AT, stopToken); };
    const Seconds duration = MeasureDuration(finish);

    for (const double share : {0.05, 0.3, 0.6, 0.8})
    {
        EXPECT_LT(MeasureStop(share * duration, finish), Seconds{1.0}) << "stopped after a share of " << share;
    }
}

TEST(ReferenceBuilderTest, shouldNotStartWhenItIsAlreadyStopped)
{
    CReferenceBuilder builder = ReadTwice(DrawNuts(1));
    CReferenceBuilder surveyed = Survey(DrawNuts(1));
    std::stop_source source;
    source.request_stop();

    const auto parts = surveyed.FindParts(source.get_token());
    const BuildResult result = builder.Finish("nut", CREATED_AT, source.get_token());

    ASSERT_FALSE(parts.has_value() || result.has_value());
    EXPECT_EQ(parts.error().error, ReferenceBuildError::Cancelled);
    EXPECT_EQ(result.error().error, ReferenceBuildError::Cancelled);
}
