#pragma once

#include "application_state.hh"
#include "hal/i_ble.hh"
#include "pooled_thread_base.hh"

/**
 * @brief Runs the BLE stack, enabled by AS::bluetooth::enabled, and keeps
 * AS::bluetooth::connected up to date
 *
 * Attach it first to the BLE job pool, which then starts the stack before the services
 * (e.g., GadgetBridge) on the pool. The BLE callbacks run in the context of this
 * pooled thread, so services shouldn't do work in them, but queue it and Awake() instead.
 */
class BleConnection : public PooledThreadBase
{
public:
    BleConnection(hal::IBle& ble, ApplicationState& state);

private:
    // From PooledThreadBase
    void OnStartup() final;
    std::optional<milliseconds> OnActivation() final;

    // Handle the BLE events, and call it again when it asks to
    void PollBle();

    hal::IBle& m_ble;
    ApplicationState& m_state;

    ListenerCookie m_connection_listener;
    ListenerCookie m_state_listener;
    os::TimerHandle m_poller;

    ApplicationState::PartialReadOnlyCache<AS::bluetooth::enabled> m_state_cache;
};
