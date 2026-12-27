#include "ota_updater.hh"

#include <fmt/format.h>
#include <mutex>

OtaUpdater::OtaUpdater(hal::IOtaUpdater& updater, ApplicationState& application_state)
    : m_updater(updater)
    , m_application_state(application_state)
    , m_has_been_updated(m_updater.ApplicationHasBeenUpdated())
    , m_state_listener(application_state.AttachListener<AS::ota::active>(*this))
    , m_progress([](auto) { /* Do nothing by default */ })
{
    if (m_has_been_updated)
    {
        // Wait 10s and then mark the application as valid if it has been updated
        m_application_valid_timer = StartTimer(10s, [this]() {
            m_updater.MarkApplicationAsValid();
            return std::nullopt;
        });
    }
}

std::string
OtaUpdater::GetInstructions() const
{
    const auto url = m_updater.GetUpdateUrl();

    if (url.empty())
    {
        return "Waiting for the Wifi connection...";
    }

    if (const auto ssid = m_updater.GetAccessPointSsid(); !ssid.empty())
    {
        return fmt::format("Connect to the Wifi AP {}\nand go to {}", ssid, url);
    }

    return fmt::format("Go to {}\nand upload the firmware file", url);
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
    std::optional<milliseconds> out = std::nullopt;

    if (m_doing_update)
    {
        // Awake regularly while doing the update
        out = 10ms;
    }
    else
    {
        if (m_application_state.Get<AS::ota::active>())
        {
            m_doing_update = true;
            m_application_state.Set<AS::ota::progress>(0);
            m_updater.Update([this](auto progress) {
                m_application_state.Set<AS::ota::progress>(progress);

                std::scoped_lock lock(m_mutex);
                m_progress(progress);
            });
        }
    }

    return out;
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
