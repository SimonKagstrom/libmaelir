#include "idle_watchdog_zephyr.hh"

#include <atomic>
#include <hal/nrf_wdt.h>
#include <zephyr/kernel.h>

namespace
{

// Before the static constructors, since the idle thread might run before them
constinit std::atomic_bool g_pet_watchdog {false};

} // namespace

// Zephyr's hook, called with the interrupts locked before the CPU sleeps. Directly to the hardware,
// since Zephyr's driver only pets a watchdog which it has started itself
extern "C" bool
z_arm_on_enter_cpu_idle()
{
    if (g_pet_watchdog.load(std::memory_order_relaxed))
    {
        nrf_wdt_reload_request_set(NRF_WDT, NRF_WDT_RR0);
    }

    // Do sleep
    return true;
}

void
StartIdleWatchdogPetting()
{
    g_pet_watchdog = true;
}
