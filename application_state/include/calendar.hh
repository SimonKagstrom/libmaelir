#pragma once

#include "local_time.hh"

#include <cstdint>
#include <string>
#include <vector>

/// A calendar event from the phone
struct CalendarEvent
{
    std::string title;
    uint32_t start;    ///< Seconds since the epoch
    uint32_t duration; ///< Seconds
    uint8_t color;     ///< 3-bit RGB (red 4, green 2, blue 1), never black or white

    /**
     * @brief If the event covers whole local days, i.e., starts at local midnight and ends
     * at a local midnight, or up to a minute before (e.g., 23:59)
     *
     * @param timezone_minutes the offset from UTC, e.g., AS::timezone
     */
    constexpr bool IsAllDay(int16_t timezone_minutes) const
    {
        constexpr uint32_t kSecondsPerDay = 24 * 60 * 60;
        constexpr uint32_t kLastMinute = kSecondsPerDay - 60;

        const auto rest = duration % kSecondsPerDay;

        return duration >= kLastMinute && (rest == 0 || rest >= kLastMinute) &&
               ToLocalTime(start, timezone_minutes).second_of_day == 0;
    }

    /// If it's ongoing at the time, i.e., started but not ended
    constexpr bool IsOngoing(uint32_t utc) const
    {
        return start <= utc && static_cast<uint64_t>(start) + duration > utc;
    }

    bool operator==(const CalendarEvent& other) const = default;
};

/// The upcoming events, a limited number of them
struct Calendar
{
    std::vector<CalendarEvent> events; ///< Sorted by start

    uint32_t updated; ///< The clock when received, or 0 if never

    /**
     * @brief The ongoing or next event today, or nullptr if none. All-day events are left out,
     * since they would hide the rest of the day
     *
     * @param utc the time, e.g., AS::clock
     * @param timezone_minutes the offset from UTC, e.g., AS::timezone
     */
    const CalendarEvent* NextToday(uint32_t utc, int16_t timezone_minutes) const
    {
        const auto today = ToLocalTime(utc, timezone_minutes).day;

        for (const auto& event : events)
        {
            if (event.IsAllDay(timezone_minutes) ||
                static_cast<uint64_t>(event.start) + event.duration <= utc)
            {
                continue;
            }

            // Sorted, so the rest start later
            return ToLocalTime(event.start, timezone_minutes).day <= today ? &event : nullptr;
        }

        return nullptr;
    }

    bool operator==(const Calendar& other) const = default;
};
