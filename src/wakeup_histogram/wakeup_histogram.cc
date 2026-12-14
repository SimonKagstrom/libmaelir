#include "wakeup_histogram.hh"

#include "time.hh"

namespace
{

constexpr uint32_t kSecondsPerHour = 60 * 60;

uint32_t
UptimeSeconds()
{
    return std::chrono::duration_cast<seconds>(os::GetTimeStamp()).count();
}

} // namespace

void
WakeupHistogram::Enable(uint32_t local_seconds)
{
    m_offset = local_seconds - UptimeSeconds();
    m_start_hour = local_seconds / kSecondsPerHour + 1;
    m_days = {};
    m_collecting = 0;
    m_complete = false;
}

hal::IWakeupHistogram::Day
WakeupHistogram::Read() const
{
    if (m_complete)
    {
        return {m_days[m_collecting ^ 1], true};
    }

    return {m_days[m_collecting], false};
}

void
WakeupHistogram::Record()
{
    if (m_start_hour == 0)
    {
        return;
    }

    const auto hour = LocalHour();
    if (hour < m_start_hour)
    {
        // Before the first whole hour
        return;
    }

    if (const auto passed = hour - m_start_hour; passed >= kHours)
    {
        // A whole day has been collected, so it's read from now on
        m_collecting ^= 1;
        m_days[m_collecting] = {};
        if (passed >= 2 * kHours)
        {
            // A whole day without wakeups followed, so that's the last complete one
            m_days[m_collecting ^ 1] = {};
        }
        m_start_hour += passed / kHours * kHours;
        m_complete = true;
    }

    m_days[m_collecting][hour % kHours]++;
}

uint32_t
WakeupHistogram::LocalHour() const
{
    // Wraps like the offset, so the sum is right
    return (UptimeSeconds() + m_offset) / kSecondsPerHour;
}
