#include "SystemClock.h"

#include <chrono>
#include <ctime>

#include "LocalTime.h"

static constexpr int FIRST_YEAR_OF_TM = 1900;
static constexpr long SECONDS_PER_MINUTE = 60;

LocalTime CSystemClock::Now() const noexcept
{
    // Read once for all values, because the second could change between two readings.
    const std::chrono::sys_time<std::chrono::milliseconds> now = std::chrono::floor<std::chrono::milliseconds>(std::chrono::system_clock::now());
    const std::chrono::sys_seconds second = std::chrono::floor<std::chrono::seconds>(now);
    const std::time_t time = std::chrono::system_clock::to_time_t(second);
    // The time zones of the standard library are experimental in libc++, and `std::localtime` is not for several threads.
    std::tm local{};
    localtime_r(&time, &local);

    return {
        .iYear = local.tm_year + FIRST_YEAR_OF_TM,
        .iMonth = local.tm_mon + 1,
        .iDay = local.tm_mday,
        .iHour = local.tm_hour,
        .iMinute = local.tm_min,
        .iSecond = local.tm_sec,
        .iUtcOffsetMinutes = static_cast<int>(local.tm_gmtoff / SECONDS_PER_MINUTE),
        .iMillisecond = static_cast<int>((now - second).count()),
    };
}
