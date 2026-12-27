#include "SystemClock.h"

#include <chrono>
#include <ctime>

#include "LocalTime.h"

static constexpr int FIRST_YEAR_OF_TM = 1900;
static constexpr long SECONDS_PER_MINUTE = 60;

LocalTime CSystemClock::Now() const noexcept
{
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    // The time zones of the standard library are experimental in libc++, and `std::localtime` is not for several threads.
    std::tm local{};
    localtime_r(&now, &local);

    return {
        .iYear = local.tm_year + FIRST_YEAR_OF_TM,
        .iMonth = local.tm_mon + 1,
        .iDay = local.tm_mday,
        .iHour = local.tm_hour,
        .iMinute = local.tm_min,
        .iSecond = local.tm_sec,
        .iUtcOffsetMinutes = static_cast<int>(local.tm_gmtoff / SECONDS_PER_MINUTE),
    };
}
