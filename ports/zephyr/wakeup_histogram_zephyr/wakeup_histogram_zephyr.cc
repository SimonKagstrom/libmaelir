#include "hal/i_wakeup_histogram.hh"
#include "hourly_histogram.hh"

namespace
{

// Before the static constructors, since the idle thread might run before them. Single core only
constinit HourlyHistogram g_histogram;

} // namespace

// Overrides the weak one in Zephyr's user tracing. Called each time the idle thread goes to sleep,
// with the interrupts locked. Linked only if WakeupHistogram() is used
extern "C" void sys_trace_idle_user(void);

extern "C" void
sys_trace_idle_user(void)
{
    g_histogram.Add();
}

IHourlyHistogram&
hal::WakeupHistogram()
{
    return g_histogram;
}
