#pragma once

#include <cstdint>

/// Local time, from the UTC clock and the timezone
struct LocalTime
{
    /// Days since 1970-01-01, in local time
    int32_t day;
    /// Seconds since local midnight, [0, 86400)
    uint32_t second_of_day;

    uint32_t Hour() const
    {
        return second_of_day / (60 * 60);
    }

    uint32_t Minute() const
    {
        return (second_of_day / 60) % 60;
    }
};

/**
 * @brief The local time from the UTC clock (seconds since the epoch) and the timezone offset
 *
 * @param utc e.g., AS::clock
 * @param timezone_minutes the offset from UTC, e.g., AS::timezone
 */
constexpr LocalTime
ToLocalTime(uint32_t utc, int16_t timezone_minutes)
{
    constexpr int32_t kSecondsPerDay = 24 * 60 * 60;

    // 32-bit only: Split off the days first, so the offset can't overflow. The offset then
    // shifts the day (floor division)
    const auto local_seconds = static_cast<int32_t>(utc % kSecondsPerDay) + timezone_minutes * 60;
    const auto day_shift =
        local_seconds / kSecondsPerDay - (local_seconds % kSecondsPerDay < 0 ? 1 : 0);

    return {
        .day = static_cast<int32_t>(utc / kSecondsPerDay) + day_shift,
        .second_of_day =
            static_cast<uint32_t>(((local_seconds % kSecondsPerDay) + kSecondsPerDay) %
                                  kSecondsPerDay),
    };
}
