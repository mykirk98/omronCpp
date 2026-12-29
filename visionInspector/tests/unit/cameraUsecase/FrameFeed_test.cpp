#include "FrameFeed.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <latch>
#include <optional>
#include <thread>
#include <vector>

#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "CameraFrame.h"

using std::chrono::milliseconds;
using std::chrono::nanoseconds;
using std::chrono::seconds;
using std::chrono::steady_clock;

static constexpr steady_clock::time_point START{std::chrono::hours{1}};

/** @brief Make an image that the computer received at a time. */
static CameraFrame MakeFrame(steady_clock::time_point receivedAt)
{
    return {.image = cv::Mat(2, 3, CV_8UC1, cv::Scalar{0}), .receivedAt = receivedAt};
}

TEST(CFrameFeedTest, shouldHaveNoImageBeforeTheFirstOneArrives)
{
    const CFrameFeed feed;

    EXPECT_TRUE(feed.GetLatest().image.empty());
}

TEST(CFrameFeedTest, shouldGiveTheNewestImageWithoutCopyingItsPixels)
{
    CFrameFeed feed;
    const CameraFrame older = MakeFrame(START);
    const CameraFrame newer = MakeFrame(START + milliseconds{100});

    feed.Accept(older);
    EXPECT_EQ(feed.GetLatest().image.data, older.image.data);
    feed.Accept(newer);
    EXPECT_EQ(feed.GetLatest().image.data, newer.image.data);
}

TEST(CFrameFeedTest, shouldNumberTheImagesInTheOrderOfTheirArrival)
{
    CFrameFeed feed;
    const CameraFrame frame = MakeFrame(START);

    EXPECT_EQ(feed.GetLatest().number, 0);
    feed.Accept(frame);
    EXPECT_EQ(feed.GetLatest().number, 1);
    EXPECT_EQ(feed.GetLatest().number, 1);
    // The number tells two images apart also when nothing else does.
    feed.Accept(frame);
    EXPECT_EQ(feed.GetLatest().number, 2);
}

TEST(CFrameFeedTest, shouldKeepOnlyTheNewestOfAThousandImages)
{
    CFrameFeed feed;
    std::vector<CameraFrame> frames;
    for (int i = 0; i < 1000; ++i)
    {
        frames.push_back(MakeFrame(START + i * milliseconds{100}));
        feed.Accept(frames.back());
    }

    // The test holds every image once itself.
    const auto isKept = [](const CameraFrame& frame) { return frame.image.u->refcount > 1; };
    EXPECT_EQ(std::ranges::count_if(frames, isKept), 1);
    EXPECT_TRUE(isKept(frames.back()));
}

TEST(CFrameFeedTest, shouldTellWhenTheNewestImageArrived)
{
    CFrameFeed feed;

    EXPECT_EQ(feed.GetLastArrival(), std::nullopt);
    feed.Accept(MakeFrame(START));
    EXPECT_EQ(feed.GetLastArrival(), START);
    // Also when the camera was silent for longer than the images are counted.
    feed.Accept(MakeFrame(START + 2 * CFrameFeed::COUNTED_TIME));
    EXPECT_EQ(feed.GetLastArrival(), START + 2 * CFrameFeed::COUNTED_TIME);
}

TEST(CFrameFeedTest, shouldCountTheImagesThatArrivedAfterATime)
{
    CFrameFeed feed;

    EXPECT_EQ(feed.CountSince(START), 0);
    // Nobody asks for an image in between, so the feed skips all but the last one.
    for (int i = 0; i <= 50; ++i)
    {
        feed.Accept(MakeFrame(START + i * milliseconds{100}));
    }

    const steady_clock::time_point now = START + seconds{5};
    EXPECT_EQ(feed.CountSince(now - seconds{2}), 20);
    EXPECT_EQ(feed.CountSince(now - milliseconds{1}), 1);
    EXPECT_EQ(feed.CountSince(now), 0);
    EXPECT_EQ(feed.CountSince(START - milliseconds{1}), 51);
}

TEST(CFrameFeedTest, shouldForgetWhenTheImagesArrivedThatAreTooOldToBeCounted)
{
    CFrameFeed feed;
    // The fastest camera sends 70 images per second, here for 10 minutes.
    constexpr int IMAGES_PER_SECOND = 70;
    constexpr int SECONDS = 600;
    for (int i = 0; i < SECONDS * IMAGES_PER_SECOND; ++i)
    {
        feed.Accept(MakeFrame(START + i * nanoseconds{seconds{1}} / IMAGES_PER_SECOND));
    }

    const size_t knownCount = CFrameFeed::COUNTED_TIME.count() * IMAGES_PER_SECOND;
    EXPECT_EQ(feed.CountSince(START - seconds{1}), knownCount);
    // The images within that time are all still counted.
    const steady_clock::time_point newest = feed.GetLastArrival().value();
    EXPECT_EQ(feed.CountSince(newest - CFrameFeed::COUNTED_TIME), knownCount);
    EXPECT_EQ(feed.CountSince(newest - seconds{2}), 2 * IMAGES_PER_SECOND);
}

TEST(CFrameFeedTest, shouldBeReadByOneThreadWhileAnotherOneBringsImages)
{
    constexpr uint64_t IMAGE_COUNT = 20'000;
    // The images are numbered as the feed does it, so that the reader sees whether an image and its number belong together.
    const auto getGrey = [](uint64_t number) { return static_cast<uint8_t>(number % 256); };
    CFrameFeed feed;
    std::latch started{2};
    std::atomic<bool> bAllSent = false;
    std::jthread camera{[&] {
        started.arrive_and_wait();
        for (uint64_t number = 1; number <= IMAGE_COUNT; ++number)
        {
            feed.Accept({.image = cv::Mat(1, 1, CV_8UC1, cv::Scalar{static_cast<double>(getGrey(number))}), .receivedAt = START + number * milliseconds{1}});
        }
        bAllSent = true;
    }};

    started.arrive_and_wait();
    uint64_t lastNumber = 0;
    while (!bAllSent)
    {
        const CFrameFeed::Latest latest = feed.GetLatest();
        ASSERT_GE(latest.number, lastNumber);
        ASSERT_TRUE(latest.number == 0 || latest.image.at<uint8_t>(0, 0) == getGrey(latest.number));
        lastNumber = latest.number;
        ASSERT_GE(feed.GetLastArrival().value_or(START), START + latest.number * milliseconds{1});
        ASSERT_GE(feed.CountSince(START), std::min<uint64_t>(latest.number, 1));
    }

    EXPECT_EQ(feed.GetLatest().number, IMAGE_COUNT);
}
