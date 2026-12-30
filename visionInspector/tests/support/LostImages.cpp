#include "LostImages.h"

#include <chrono>
#include <cstdint>

#include <gtest/gtest.h>
#include <opencv2/core.hpp>

#include "CameraRoster.h"
#include "CheckedCamera.h"
#include "FakeLiveCamera.h"

/** @brief Let a camera send an image that shows how many others got lost, and read the number that a person sees then. */
static uint64_t CountAfterLoss(CCameraRoster& roster, CFakeLiveCamera& camera, uint64_t lostCount, std::chrono::steady_clock::time_point shownAt)
{
    // The image comes first, because the program may look between the two and would take the loss for an earlier one.
    EXPECT_TRUE(camera.SendFrame({.image = cv::Mat(2, 2, CV_8UC3), .receivedAt = shownAt}));
    camera.SetLostFrameCount(lostCount);

    uint64_t count = 0;
    EXPECT_TRUE(roster.Use(camera.GetCamera().sSerialNumber, [&count](CCheckedCamera& checked) { count = checked.ReadLostCount(); }));
    return count;
}

void ExpectCountedAnew(CCameraRoster& roster, CFakeLiveCamera& camera, uint64_t lostCount, std::chrono::steady_clock::time_point earliest, std::chrono::steady_clock::time_point latest)
{
    EXPECT_EQ(CountAfterLoss(roster, camera, lostCount + 1, earliest + CCheckedCamera::LATE_LOSS_TIME - std::chrono::nanoseconds{1}), 0);
    EXPECT_EQ(CountAfterLoss(roster, camera, lostCount + 2, latest + CCheckedCamera::LATE_LOSS_TIME), 1);
}
