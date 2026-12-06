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
    constexpr int64_t kSecondsPerDay = 24 * 60 * 60;

    // 64 bits, since the offset can push it outside of the uint32_t range
    const auto local = static_cast<int64_t>(utc) + timezone_minutes * 60;
    const auto seconds_of_day = ((local % kSecondsPerDay) + kSecondsPerDay) % kSecondsPerDay;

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
