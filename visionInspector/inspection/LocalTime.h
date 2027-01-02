#pragma once

/**
 * @brief A moment as the clock on the wall shows it, together with how far that clock is from UTC.
 */
struct LocalTime
{
    int iYear = 0;             ///< Year of the calendar
    int iMonth = 0;            ///< Month, from 1 to 12
    int iDay = 0;              ///< Day of the month, from 1
    int iHour = 0;             ///< Hour, from 0 to 23
    int iMinute = 0;           ///< Minute, from 0 to 59
    int iSecond = 0;           ///< Second, from 0 to 59
    int iUtcOffsetMinutes = 0; ///< Local time minus UTC, in minutes
    int iMillisecond = 0;      ///< Millisecond, from 0 to 999

    bool operator==(const LocalTime&) const = default;
};
