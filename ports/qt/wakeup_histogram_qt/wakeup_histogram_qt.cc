#include "hal/i_wakeup_histogram.hh"

namespace
{

// A fake, for the screens which show it: a made-up complete day once enabled
class WakeupHistogramQt : public hal::IWakeupHistogram
{
public:
    void Enable(uint32_t) final
    {
        m_enabled = true;
    }

    Day Read() const final
    {
        Day day;

        if (!m_enabled)
        {
            return day;
        }

        // A few timer wakeups per hour at night, and more during the day
        for (auto hour = 0u; hour < kHours; hour++)
        {
            const auto night = hour < 7 || hour >= 22;

            day.wakeups[hour] = night ? 18 + hour % 4 : 3600 + 97 * hour;
        }
        day.complete = true;

        return day;
    }

private:
    bool m_enabled {false};
};

} // namespace

hal::IWakeupHistogram&
hal::IWakeupHistogram::Instance()
{
    static WakeupHistogramQt histogram;

    return histogram;
}
