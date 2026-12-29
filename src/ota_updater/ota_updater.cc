#include "ota_updater.hh"

#include <mutex>
#include <utility>

OtaUpdater::OtaUpdater(hal::IOtaUpdater& updater,
                       hal::IWatchdog& watchdog,
                       ApplicationState& application_state,
                       PostOffice<MSG::AllMessages>& post_office,
                       std::optional<milliseconds> timeout)
    : m_updater(updater)
    , m_watchdog(watchdog)
    , m_application_state(application_state)
    , m_timeout(timeout)
    , m_mailbox(post_office.Subscribe<MSG::application_is_valid>(*this))
    , m_state_listener(application_state.AttachListener<AS::ota::active, AS::ota::progress>(*this))
    , m_progress([](auto) { /* Do nothing by default */ })
    , m_has_been_updated(m_updater.ApplicationHasBeenUpdated())
{
    // Already here, to be set when the other threads start
    m_application_state.Set<AS::ota::application_updated>(m_has_been_updated);
}

std::string
OtaUpdater::GetInstructions() const
{
    // Context: Probably another thread
    return m_updater.GetInstructions();
}

bool
OtaUpdater::ApplicationHasBeenUpdated() const
{
    // Context: Probably another thread
    return m_has_been_updated;
}

std::optional<milliseconds>
OtaUpdater::OnActivation()
{
    m_mailbox->Collect().On<MSG::application_is_valid>([this]() {
        if (m_has_been_updated && !std::exchange(m_marked_as_valid, true))
        {
            m_updater.MarkApplicationAsValid();
            // Still set if that failed
            m_application_state.Set<AS::ota::application_updated>(
                m_updater.ApplicationHasBeenUpdated());
        }
    });

    if (const auto active = m_application_state.Get<AS::ota::active>(); active != m_doing_update)
    {
        m_doing_update = active;
        if (active)
        {
            StartUpdate();
        }
        else
        {
            StopUpdate();
        }
    }
    else if (m_doing_update &&
             m_application_state.Get<AS::ota::progress>() != m_last_progress)
    {
        RestartTimeout();
    }

    return std::nullopt;
}

void
OtaUpdater::StartUpdate()
{
    m_application_state.Set<AS::ota::progress>(0);
    // Before the update, which might block
    RestartTimeout();
    m_watchdog.Pet();
    m_watchdog_timer = StartTimer(kWatchdogInterval, [this]() {
        m_watchdog.Pet();

        return kWatchdogInterval;
    });

    m_updater.Update([this](auto progress) {
        m_application_state.Set<AS::ota::progress>(progress);

        std::scoped_lock lock(m_mutex);
        m_progress(progress);
    });
}

void
OtaUpdater::StopUpdate()
{
    m_timeout_timer = nullptr;
    m_watchdog_timer = nullptr;
    m_updater.Stop();
    m_application_state.Set<AS::ota::progress>(0);
}

void
OtaUpdater::RestartTimeout()
{
    m_last_progress = m_application_state.Get<AS::ota::progress>();
    if (!m_timeout)
    {
        return;
    }

    m_timeout_timer = StartTimer(*m_timeout, [this]() {
        // Stopped by the state change, as when it's cleared by others
        m_application_state.Set<AS::ota::active>(false);

        return std::nullopt;
    });
}

ListenerCookie
OtaUpdater::SubscribeOnProgress(const std::function<void(uint8_t)>& progress)
{
    std::scoped_lock lock(m_mutex);
    m_progress = progress;

    return ListenerCookie([this]() {
        std::scoped_lock release_lock(m_mutex);
        m_progress = [](auto) { /* nop! */ };
    });
}
