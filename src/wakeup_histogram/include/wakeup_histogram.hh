#pragma once

#include "hal/i_wakeup_histogram.hh"

/**
 * @brief The wakeup histogram, without the hook which calls Record()
 *
 * The local time is the uptime (os::GetTimeStamp()) plus the offset from Enable(), so it
 * doesn't depend on AS::clock, and wraps with the uptime after ~49 days.
 */
class WakeupHistogram : public hal::IWakeupHistogram
{
public:
    void Enable(uint32_t local_seconds) final;

    Day Read() const final;

    /**
     * @brief Count a wakeup. Does nothing until enabled
     *
     * Called each time the CPU goes back to sleep, i.e., from the idle thread. Must not preempt
     * the other methods, which holds for the idle thread on a single core.
     */
    void Record();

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
