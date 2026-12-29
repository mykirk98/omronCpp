#include "Brightness.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <thread>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <opencv2/core.hpp>

using testing::Each;

/** @brief Make an image of random pixels whose number is no power of two, so that the shares are not exact. */
static cv::Mat MakeNoise(int iType, uint64_t seed)
{
    cv::Mat image(37, 53, iType);
    cv::RNG{seed}.fill(image, cv::RNG::UNIFORM, 0, 256);
    return image;
}

TEST(BrightnessTest, shouldTakeTheValueOfAGreyPixelAsItsBrightness)
{
    const cv::Mat image = cv::Mat_<uchar>{0, 100, 101, 255};

    std::array<double, Brightness::BIN_COUNT> expected{};
    expected[0] = 0.25;
    expected[25] = 0.5;
    expected[63] = 0.25;
    EXPECT_EQ(MeasureBrightness(image).shares, expected);
}

TEST(BrightnessTest, shouldDivideTheValuesIntoBinsOfTheSameWidth)
{
    cv::Mat image(1, 256, CV_8UC1);
    for (int i = 0; i < image.cols; ++i)
    {
        image.at<uchar>(0, i) = static_cast<uchar>(i);
    }

    EXPECT_THAT(MeasureBrightness(image).shares, Each(1.0 / 64.0));
}

TEST(BrightnessTest, shouldTakeTheGreatestOfTheThreeColorsAsTheBrightness)
{
    const std::vector<cv::Vec3b> pixels{{200, 10, 20}, {10, 200, 20}, {10, 20, 200}, {40, 40, 40}};

    std::array<double, Brightness::BIN_COUNT> expected{};
    expected[10] = 0.25;
    expected[50] = 0.75;
    EXPECT_EQ(MeasureBrightness(cv::Mat(pixels)).shares, expected);
}

TEST(BrightnessTest, shouldCallAGreyPixelClippedOnlyAtTheGreatestValue)
{
    const cv::Mat image = cv::Mat_<uchar>{255, 254, 252, 0};

    EXPECT_EQ(MeasureBrightness(image).clippedShare, 0.25);
}

TEST(BrightnessTest, shouldCallAPixelClippedWhenOneOfItsColorsIs)
{
    const std::vector<cv::Vec3b> pixels{{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {254, 254, 254}};

    EXPECT_EQ(MeasureBrightness(cv::Mat(pixels)).clippedShare, 0.75);
}

TEST(BrightnessTest, shouldHaveSharesThatAddUpToOne)
{
    for (const cv::Mat& image : {MakeNoise(CV_8UC1, 1), MakeNoise(CV_8UC3, 2)})
    {
        const Brightness brightness = MeasureBrightness(image);

        EXPECT_NEAR(std::reduce(brightness.shares.begin(), brightness.shares.end()), 1.0, 1e-12);
    }
}

TEST(BrightnessTest, shouldGiveTheSameValuesToSeveralThreads)
{
    std::vector<cv::Mat> images;
    std::vector<Brightness> expected;
    for (uint64_t seed = 1; seed <= 8; ++seed)
    {
        images.push_back(MakeNoise(seed % 2 == 0 ? CV_8UC1 : CV_8UC3, seed));
        expected.push_back(MeasureBrightness(images.back()));
    }

    std::vector<std::vector<Brightness>> results(images.size());
    {
        std::vector<std::jthread> threads;
        for (size_t index = 0; index < images.size(); ++index)
        {
            threads.emplace_back([&image = images[index], &ownResults = results[index]] {
                for (int iRound = 0; iRound < 100; ++iRound)
                {
                    ownResults.push_back(MeasureBrightness(image));
                }
            });
        }
    }

    for (size_t index = 0; index < images.size(); ++index)
    {
        ASSERT_EQ(results[index].size(), 100U);
        for (const Brightness& result : results[index])
        {
            EXPECT_EQ(result.shares, expected[index].shares);
            EXPECT_EQ(result.clippedShare, expected[index].clippedShare);
        }
    }
}
