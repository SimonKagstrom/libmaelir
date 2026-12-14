#include "wakeup_histogram.hh"

namespace
{

// Before the static constructors, since the idle thread might run before them. Single core only
constinit WakeupHistogram g_histogram;

} // namespace

// Overrides the weak one in Zephyr's user tracing. Called each time the idle thread goes to sleep,
// with the interrupts locked. Linked only if Instance() is used
extern "C" void sys_trace_idle_user(void);

extern "C" void
sys_trace_idle_user(void)
{
    g_histogram.Record();
}

hal::IWakeupHistogram&
hal::IWakeupHistogram::Instance()
{
    return g_histogram;
}
