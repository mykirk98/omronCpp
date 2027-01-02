#include "SyncSet.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "LocalTime.h"

static constexpr double NANOSECONDS_PER_MILLISECOND = 1'000'000.0;

/** @brief Tell whether the image of a camera arrived, even if it could not be saved. */
static bool HasArrived(const SetShot& shot) noexcept
{
    return !shot.missing || *shot.missing == MissingReason::NotSaved;
}

/**
 * @brief Find when a camera started to expose.
 * @param shot Shot of a camera whose image arrived and that followed a clock.
 * @return Time in ns of the clock of the camera.
 */
static int64_t GetExposureStartNs(const SetShot& shot)
{
    // Whole numbers, because a time of today in nanoseconds is too large for a `double` to hold it exactly.
    return shot.cameraTimeNs.value() - std::llround(shot.exposureMs.value() * NANOSECONDS_PER_MILLISECOND);
}

std::vector<std::optional<int>> sets::NumberClocks(std::span<const std::optional<std::string>> clocks)
{
    std::map<std::string_view, int> numbersByClock;
    std::vector<std::optional<int>> numbers;
    numbers.reserve(clocks.size());
    for (const std::optional<std::string>& clock : clocks)
    {
        if (!clock)
        {
            numbers.emplace_back(std::nullopt);
            continue;
        }

        const int iNext = static_cast<int>(numbersByClock.size()) + 1;
        numbers.emplace_back(numbersByClock.try_emplace(*clock, iNext).first->second);
    }

    return numbers;
}

SetSpread sets::MeasureSpread(const SyncSet& set)
{
    std::map<int, std::vector<int64_t>> startsByClock;
    bool bAllFollowAClock = true;
    for (const SetShot& shot : set.shots)
    {
        if (!HasArrived(shot))
        {
            continue;
        }

        if (!shot.clockNumber)
        {
            bAllFollowAClock = false;
            continue;
        }

        startsByClock[*shot.clockNumber].push_back(GetExposureStartNs(shot));
    }

    SetSpread spread{.bSplit = startsByClock.size() > 1};
    if (!bAllFollowAClock)
    {
        return spread;
    }

    for (const auto& [iClockNumber, starts] : startsByClock)
    {
        if (starts.size() > 1)
        {
            const auto [earliest, latest] = std::ranges::minmax(starts);
            spread.milliseconds = std::max(spread.milliseconds.value_or(0.0), static_cast<double>(latest - earliest) / NANOSECONDS_PER_MILLISECOND);
        }
    }

    return spread;
}

size_t sets::CountSaved(const SyncSet& set) noexcept
{
    return static_cast<size_t>(std::ranges::count_if(set.shots, [](const SetShot& shot) { return !shot.missing; }));
}

std::string sets::FormatTime(const LocalTime& time)
{
    const int iOffset = std::abs(time.iUtcOffsetMinutes);
    return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}.{:03}{}{:02}:{:02}", time.iYear, time.iMonth, time.iDay, time.iHour, time.iMinute, time.iSecond, time.iMillisecond, time.iUtcOffsetMinutes < 0 ? '-' : '+', iOffset / 60, iOffset % 60);
}
