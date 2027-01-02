#include "CameraWatch.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Brightness.h"
#include "CameraDescriptor.h"
#include "CameraNotice.h"
#include "CameraNoticeBoard.h"
#include "CameraRoster.h"
#include "CameraRow.h"
#include "CheckedCamera.h"
#include "FrameFeed.h"
#include "ICameraWatchObserver.h"

static constexpr double BITS_PER_BYTE = 8.0;
static constexpr double BITS_PER_MEGABIT = 1'000'000.0;

/** @brief Tell whether a camera should have sent an image for too long. */
static bool IsSilent(const CFrameFeed& feed, std::chrono::steady_clock::time_point connectedAt, std::chrono::steady_clock::time_point now)
{
    // The last image can be from before the camera was connected again, came back from the inspection or captured a set.
    const std::chrono::steady_clock::time_point waitingSince = std::max(feed.GetLastArrival().value_or(connectedAt), connectedAt);
    return now - waitingSince >= CCameraWatch::LOST_AFTER;
}

/** @brief Average the images per second that arrived until a time, also when more have arrived since. */
static double MeasureRate(const CFrameFeed& feed, std::chrono::steady_clock::time_point now)
{
    // The later images are counted first, so that one that arrives between the two counts is not only in the number that is taken away.
    const size_t laterCount = feed.CountSince(now);
    const size_t windowCount = feed.CountSince(now - CCameraWatch::RATE_WINDOW);
    // When this look is later than `CFrameFeed::COUNTED_TIME`, the feed may also have forgotten later images between the two counts.
    const size_t count = windowCount - std::min(windowCount, laterCount);
    return static_cast<double>(count) / std::chrono::duration<double>{CCameraWatch::RATE_WINDOW}.count();
}

/** @brief Put what arrived over each port beside the speed of its link, in the order of the ports. */
static std::vector<PortLoad> ListLoads(const std::vector<NumberedPort>& ports, const std::map<int, double>& bitsPerSecond)
{
    std::vector<PortLoad> loads;
    for (const auto& [iNumber, port] : ports)
    {
        if (const auto found = bitsPerSecond.find(iNumber); found != bitsPerSecond.end())
        {
            loads.push_back({.iPortNumber = iNumber,
                             .megabitsPerSecond = found->second / BITS_PER_MEGABIT,
                             .limitMegabitsPerSecond = port.linkBitsPerSecond.transform([](uint64_t speed) { return static_cast<double>(speed) / BITS_PER_MEGABIT; })});
        }
    }

    return loads;
}

CCameraWatch::CCameraWatch(CCameraRoster& roster, CCameraNoticeBoard& notices, ICameraWatchObserver& observer)
    : m_roster{roster},
      m_notices{notices},
      m_observer{observer}
{
}

void CCameraWatch::Tick(std::chrono::steady_clock::time_point now)
{
    std::vector<CameraStats> cameras;
    std::map<int, double> bitsPerSecond; // By the number of the port.
    const bool bUsedEach = m_roster.UseEachConnected([&](CCheckedCamera& camera, int iPortNumber, std::chrono::steady_clock::time_point connectedAt) {
        if (IsSilent(camera.GetFeed(), connectedAt, now))
        {
            GiveUp(camera.GetCamera(), now);
            return;
        }

        CheckBalance(camera, now);
        const double receivedPerSecond = MeasureRate(camera.GetFeed(), now);
        cameras.push_back({.sSerialNumber = camera.GetCamera().sSerialNumber, .receivedPerSecond = receivedPerSecond, .lostCount = CheckLostCount(camera, connectedAt, now)});
        bitsPerSecond[iPortNumber] += receivedPerSecond * static_cast<double>(camera.GetFormat().bytesPerFrame) * BITS_PER_BYTE;
    });
    if (!bUsedEach)
    {
        // A set is being captured. Until it ends, a person still sees what was measured before, and not that no camera is connected.
        return;
    }

    m_observer.OnStats(cameras, ListLoads(m_roster.GetPorts(), bitsPerSecond));
    MeasureSelected();
}

void CCameraWatch::GiveUp(const CameraDescriptor& camera, std::chrono::steady_clock::time_point now)
{
    m_roster.MarkLost(camera.sSerialNumber, now);
    // The next connection counts from zero.
    m_losses.erase(camera.sSerialNumber);
    m_notices.Show(CameraLost{.camera = camera}, std::format("no image for {}", LOST_AFTER));
}

void CCameraWatch::CheckBalance(CCheckedCamera& camera, std::chrono::steady_clock::time_point now)
{
    if (camera.PollBalance(now) == BalanceProgress::TimedOut)
    {
        m_notices.Show(WhiteBalanceNotDone{.camera = camera.GetCamera()}, std::format("not done after {}", CCheckedCamera::BALANCE_TIMEOUT));
    }
}

uint64_t CCameraWatch::CheckLostCount(CCheckedCamera& camera, std::chrono::steady_clock::time_point connectedAt, std::chrono::steady_clock::time_point now)
{
    const uint64_t lostCount = camera.ReadLostCount();
    const ImagesNotReceived notice{.camera = camera.GetCamera(), .lostCount = lostCount};
    LossHistory& losses = m_losses.try_emplace(camera.GetCamera().sSerialNumber, LossHistory{.connectedAt = connectedAt}).first->second;
    if (lostCount < losses.count)
    {
        // The count began at zero again, so all of its images are new.
        losses = {.connectedAt = connectedAt};
    }
    else if (connectedAt != losses.connectedAt)
    {
        // The inspection had the camera, maybe for hours, or a set was captured, and nobody saw when its images got lost there. A
        // camera that was checked again looks the same when it has already lost as many as before, and then those few are not told either.
        losses = {.connectedAt = connectedAt, .count = lostCount};
        m_notices.UpdateImagesNotReceived(notice);
    }

    if (lostCount == losses.count)
    {
        return lostCount;
    }

    losses.growths.push_back({.seenAt = now, .countBefore = std::exchange(losses.count, lostCount)});
    while (losses.growths.front().seenAt <= now - LOSS_WINDOW)
    {
        losses.growths.pop_front();
    }
    if (const uint64_t newCount = lostCount - losses.growths.front().countBefore; newCount >= MANY_LOST_IMAGES)
    {
        m_notices.Show(notice, std::format("{} images did not arrive within {}", newCount, LOSS_WINDOW));
    }
    else
    {
        m_notices.UpdateImagesNotReceived(notice);
    }

    return lostCount;
}

void CCameraWatch::MeasureSelected()
{
    CFrameFeed::Latest latest;
    const std::optional<std::string> selected = m_roster.GetSelected();
    if (selected)
    {
        m_roster.Use(*selected, [&latest](const CCheckedCamera& camera) { latest = camera.GetFeed().GetLatest(); });
    }

    const bool bHasImage = latest.number > 0;
    const MeasuredImage image = bHasImage ? MeasuredImage{.sSerialNumber = *selected, .number = latest.number} : MeasuredImage{};
    if (m_measured == image)
    {
        return;
    }

    // Not while the camera is used, because others may wait for it.
    m_observer.OnBrightness(bHasImage ? std::optional{CameraBrightness{.sSerialNumber = *selected, .brightness = MeasureBrightness(latest.image)}} : std::nullopt);
    m_measured = image;
}
