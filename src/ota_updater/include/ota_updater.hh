#pragma once

#include "application_state.hh"
#include "hal/i_ota_updater.hh"
#include "listener_cookie.hh"
#include "messages.hh"
#include "mutex.hh"
#include "pooled_thread_base.hh"
#include "post_office.hh"

#include <memory>
#include <optional>
#include <string>

/**
 * @brief Accepts updates while AS::ota::active is set, with the progress in AS::ota::progress
 *
 * A new application, i.e., when AS::ota::application_updated is set, is rolled back on the next
 * reset, unless MSG::application_is_valid is sent.
 */
class OtaUpdater : public PooledThreadBase
{
public:
    /// @param timeout clear AS::ota::active after this long without progress, or nullopt to keep it
    OtaUpdater(hal::IOtaUpdater& updater,
               ApplicationState& application_state,
               PostOffice<MSG::AllMessages>& post_office,
               std::optional<milliseconds> timeout = std::nullopt);

    ListenerCookie SubscribeOnProgress(const std::function<void(uint8_t)>& progress);

    bool ApplicationHasBeenUpdated() const;

    // What to do to update. Can change, e.g., when the Wifi is connected
    std::string GetInstructions() const;

private:
    std::optional<milliseconds> OnActivation() final;

    void StartUpdate();
    void StopUpdate();
    void RestartTimeout();

    hal::IOtaUpdater& m_updater;
    ApplicationState& m_application_state;
    const std::optional<milliseconds> m_timeout;

    std::unique_ptr<Mailbox<MSG::AllMessages>> m_mailbox;
    ListenerCookie m_state_listener;
    std::function<void(uint8_t)> m_progress;
    os::TimerHandle m_timeout_timer;

    os::mutex m_mutex;

    const bool m_has_been_updated;
    bool m_marked_as_valid {false};
    bool m_doing_update {false};
    // For the timeout
    uint8_t m_last_progress {0};
};
