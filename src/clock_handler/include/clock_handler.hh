#pragma once

#include "application_state.hh"
#include "messages.hh"
#include "pooled_thread_base.hh"
#include "post_office.hh"

#include <memory>

/**
 * Keeps AS::clock (UTC, seconds since the epoch) updated at each minute boundary, and when a
 * time is received. AS::clock stays 0 until a time has been received.
 *
 * The time comes from AS::gps::utc and the network time messages. While there is a fix, the
 * clock follows AS::gps::utc (updated every second), and the network time only sets the
 * timezone. Without a fix, or a GPS time, the network time is used, and the clock ticks on its
 * own. AS::gps is optional, i.e., without it only the network time is used.
 *
 * In AS::demo_mode, the minute ticks don't update AS::clock, which is then set by the demo.
 *
 * In AS::standby_mode, the clock doesn't tick, so that the CPU can sleep. It's updated
 * immediately when standby mode is left.
 *
 * Also keeps AS::uptime updated once a minute, with the same ticks. These start directly, without
 * a received time.
 */
class ClockHandler : public PooledThreadBase
{
public:
    ClockHandler(ApplicationState& state, PostOffice<MSG::AllMessages>& post_office);

private:
    static constexpr auto kHasGps = AS::gps::status::IsPresent() && AS::gps::utc::IsPresent();

    void OnStartup() final;
    std::optional<milliseconds> OnActivation() final;

    void StartTimerTick();

    void SetTime(uint32_t utc);

    // A fix with a time, which the clock then follows
    bool HasGpsTime() const;

    milliseconds TimeToNextMinute() const;

    // Advance the clock (if the time is known) and the uptime by the time passed
    void Tick();

    void UpdateUptime();

    ApplicationState& m_state;
    std::unique_ptr<Mailbox<MSG::AllMessages>> m_mailbox;
    os::TimerHandle m_tick_timer;

    ListenerCookie m_state_listener;
    ApplicationState::PartialReadOnlyCache<AS::gps::utc, AS::standby_mode> m_state_cache;

    uint32_t m_utc {0};
    // The time stamp of the last update, and the time since then not yet added to m_utc
    milliseconds m_last_update {0};
    milliseconds m_sub_second {0};
    // The time stamp which AS::uptime is for. Zero is the boot
    milliseconds m_uptime_updated_at {0};
};
