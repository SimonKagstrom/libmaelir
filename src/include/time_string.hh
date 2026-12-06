#pragma once

#include "time.hh"

#include <cstdint>
#include <fmt/format.h>
#include <string>
#include <utility>

static inline std::string
SecondsToString(uint32_t seconds)
{
    if (seconds >= 3600)
    {
        // Hours
        return fmt::format(
            "{:02}:{:02}:{:02}", seconds / 3600, (seconds % 3600) / 60, seconds % 60);
    }
    else
    {
        // Seconds / minutes
        return fmt::format("{:02}:{:02}", seconds / 60, seconds % 60);
    }
}

static inline std::string
SecondsToString(seconds seconds)
{
    return SecondsToString(seconds.count());
}

// The local time ("HH", "MM") from the UTC clock (seconds since the epoch) and the timezone offset
static inline std::pair<std::string, std::string>
ClockToHoursMinutesString(uint32_t utc, int16_t timezone_minutes)
{
    constexpr int32_t kSecondsPerDay = 24 * 60 * 60;

    // 32-bit only: Split off the days first, so the offset can't overflow
    const auto local_seconds = static_cast<int32_t>(utc % kSecondsPerDay) + timezone_minutes * 60;
    const auto seconds_of_day =
        ((local_seconds % kSecondsPerDay) + kSecondsPerDay) % kSecondsPerDay;

    return {fmt::format("{:02}", seconds_of_day / 3600),
            fmt::format("{:02}", (seconds_of_day % 3600) / 60)};
}

// The local time ("HH:MM") from the UTC clock (seconds since the epoch) and the timezone offset
static inline std::string
ClockToString(uint32_t utc, int16_t timezone_minutes)
{
    auto h_m = ClockToHoursMinutesString(utc, timezone_minutes);

    // Ironically, second is minutes
    return fmt::format("{}:{}", h_m.first, h_m.second);
}

// The local date ("YYYY-MM-DD") from the UTC clock (seconds since the epoch) and the timezone offset
static inline std::string
ClockToIsoDateString(uint32_t utc, int16_t timezone_minutes)
{
    constexpr int32_t kSecondsPerDay = 24 * 60 * 60;

    // 32-bit only: Split off the days, and let the offset shift them (floor division)
    const auto local_seconds = static_cast<int32_t>(utc % kSecondsPerDay) + timezone_minutes * 60;
    const auto day_shift =
        local_seconds / kSecondsPerDay - (local_seconds % kSecondsPerDay < 0 ? 1 : 0);

    // Howard Hinnant's civil_from_days, with eras of 400 years starting at 0000-03-01. Days
    // since then, which is always positive after 1970
    const uint32_t z = utc / kSecondsPerDay + 719468 + day_shift;
    const uint32_t era = z / 146097;
    const uint32_t doe = z - era * 146097;                                     // [0, 146096]
    const uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; // [0, 399]
    const uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);              // [0, 365]
    const uint32_t mp = (5 * doy + 2) / 153;                                   // [0, 11], March = 0
    const uint32_t d = doy - (153 * mp + 2) / 5 + 1;                           // [1, 31]
    const uint32_t m = mp < 10 ? mp + 3 : mp - 9;                              // [1, 12]
    const uint32_t y = yoe + era * 400 + (m <= 2 ? 1 : 0);

    return fmt::format("{:04}-{:02}-{:02}", y, m, d);
}
