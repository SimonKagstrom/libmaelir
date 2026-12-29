#include "idle_watchdog_zephyr.hh"

#include <atomic>
#include <hal/nrf_wdt.h>
#include <zephyr/kernel.h>

namespace
{

// Before the static constructors, since the idle thread might run before them
constinit std::atomic_bool g_pet_when_idle {false};

// Directly to the hardware, since Zephyr's driver only pets a watchdog which it has started itself.
// A single register write, so it can be done from several threads
void
PetWatchdog()
{
    nrf_wdt_reload_request_set(NRF_WDT, NRF_WDT_RR0);
}

} // namespace

// Zephyr's hook, called with the interrupts locked before the CPU sleeps
extern "C" bool
z_arm_on_enter_cpu_idle()
{
    if (g_pet_when_idle.load(std::memory_order_relaxed))
    {
        PetWatchdog();
    }

    // Do sleep
    return true;
}

IdleWatchdogZephyr::IdleWatchdogZephyr(ApplicationState& application_state)
    : m_application_state(application_state)
    , m_state_listener(application_state.AttachListener<AS::ota::application_updated>(*this))
{
}

void
IdleWatchdogZephyr::Pet()
{
    PetWatchdog();
}

std::optional<milliseconds>
IdleWatchdogZephyr::OnActivation()
{
    g_pet_when_idle = !m_application_state.Get<AS::ota::application_updated>();

    return std::nullopt;
}
