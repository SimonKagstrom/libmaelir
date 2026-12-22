#pragma once

#include "i_hourly_histogram.hh"

/**
 * @brief The hourly histogram, without what adds to it
 *
 * The local time is the uptime (os::GetTimeStamp()) plus the offset from Enable(), so it
 * doesn't depend on AS::clock, and wraps with the uptime after ~49 days.
 *
 * Not locked, since the wakeups are added from the idle thread, which can't preempt the others on a
 * single core. Added to from another thread, a Read() can rarely get a mix of before and after,
 * which is fine for debugging.
 */
class HourlyHistogram final : public IHourlyHistogram
{
public:
    void Enable(uint32_t local_seconds) final;

    void Add(uint32_t count = 1) final;

    Day Read() const final;

private:
    // Hours since the epoch, in local time
    uint32_t LocalHour() const;

    std::array<std::array<uint32_t, kHours>, 2> m_days {};
    // The local time minus the uptime, in seconds
    uint32_t m_offset {0};
    // The local hour the day being collected started at, or 0 when not enabled
    uint32_t m_start_hour {0};
    // The index in m_days of the day being collected
    uint8_t m_collecting {0};
    bool m_complete {false};
};
