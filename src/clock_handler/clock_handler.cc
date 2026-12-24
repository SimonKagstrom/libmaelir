#include "clock_handler.hh"

#include "time.hh"

ClockHandler::ClockHandler(ApplicationState& state, PostOffice<MSG::AllMessages>& post_office)
    : m_state(state)
    , m_mailbox(post_office.Subscribe<MSG::network_time>(*this))
    , m_state_listener(m_state.AttachListener<AS::gps::utc, AS::night_mode>(*this))
    , m_state_cache(m_state)
{
}

std::optional<milliseconds>
ClockHandler::OnActivation()
{
    m_mailbox->Collect().On<MSG::network_time>([this](auto time) {
        if (time->timezone_minutes)
        {
            m_state.Set<AS::timezone>(*time->timezone_minutes);
        }

        if (m_state.Get<AS::gps::status>() != GpsStatus::kPositionValid ||
            m_state.Get<AS::gps::utc>() == 0)
        {
            SetTime(time->utc);
            StartTimerTick();
        }
    });

    // Only changes, i.e., not a value from a fix which has since been lost
    m_state_cache.Pull()
        .OnNewValue<AS::gps::utc>([this](auto gps_utc) {
            SetTime(gps_utc);
            StartTimerTick();
        })
        .OnNewValue<AS::night_mode>([this](auto night_mode) {
            if (night_mode)
            {
                m_tick_timer = nullptr;
            }
            else if (m_utc != 0)
            {
                // Only if the time is known, since AS::clock is 0 until then
                Tick();
                StartTimerTick();
            }
        });

    return std::nullopt;
}

void
ClockHandler::SetTime(uint32_t utc)
{
    m_utc = utc;
    m_sub_second = 0ms;
    m_last_update = os::GetTimeStamp();
    m_state.Set<AS::clock>(m_utc);
}

milliseconds
ClockHandler::TimeToNextMinute() const
{
    return seconds(60 - m_utc % 60) - m_sub_second;
}

void
ClockHandler::StartTimerTick()
{
    m_tick_timer = StartTimer(TimeToNextMinute(), [this]() {
        Tick();
        return TimeToNextMinute();
    });
}

void
ClockHandler::Tick()
{
    // Since the time stamp is unsigned, this is correct also when it wraps (after ~49 days)
    const auto now = os::GetTimeStamp();
    m_sub_second += now - m_last_update;
    m_last_update = now;

    // Count whole seconds from the actual time passed, and keep the rest, so that late
    // wakeups don't cause drift
    const auto whole_seconds = std::chrono::duration_cast<seconds>(m_sub_second);
    m_sub_second -= whole_seconds;
    m_utc += whole_seconds.count();

    // The demo sets the clock in demo mode. Keep counting, to have the real time afterwards
    if (!m_state.Get<AS::demo_mode>())
    {
        m_state.Set<AS::clock>(m_utc);
    }
}
