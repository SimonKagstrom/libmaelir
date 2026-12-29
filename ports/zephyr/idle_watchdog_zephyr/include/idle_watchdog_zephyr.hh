#pragma once

#include "application_state.hh"
#include "hal/i_watchdog.hh"
#include "pooled_thread_base.hh"

/**
 * @brief Pets the watchdog from the idle thread, unless AS::ota::application_updated is set
 *
 * So a new application which doesn't work is reset by the watchdog, and rolled back.
 *
 * For a watchdog started by the bootloader, with its first channel. Each time the CPU goes to
 * sleep it's petted, so this adds no wakeups. The timeout must be longer than the longest sleep,
 * which is 256 s with Zephyr's nRF RTC timer.
 *
 * Catches a halted CPU and threads which never sleep, but not deadlocks, since the idle thread
 * still runs then. Harmless if the watchdog isn't running.
 */
class IdleWatchdogZephyr : public PooledThreadBase, public hal::IWatchdog
{
public:
    explicit IdleWatchdogZephyr(ApplicationState& application_state);

    /// Also before the application is valid
    void Pet() final;

private:
    std::optional<milliseconds> OnActivation() final;

    ApplicationState& m_application_state;
    ListenerCookie m_state_listener;
};
