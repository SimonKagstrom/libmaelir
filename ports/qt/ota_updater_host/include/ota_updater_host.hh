#pragma once

#include "base_thread.hh"
#include "hal/i_ota_updater.hh"

#include <atomic>

/**
 * @brief Made up updates, which start when the "user" uploads, i.e., on StartUpload()
 *
 * The progress is reported from this thread, which must be started.
 */
class OtaUpdaterHost : public hal::IOtaUpdater, public os::BaseThread
{
public:
    /// The time for each percent of the upload
    static constexpr milliseconds kPercentInterval = 150ms;

    /**
     * @param updated true if the application should appear as newly updated
     * @param instructions returned by GetInstructions()
     */
    OtaUpdaterHost(bool updated, std::string instructions);

    /// Upload a new firmware, as the user would. Ignored unless an update is accepted. Can be
    /// called from any thread
    void StartUpload();

private:
    // From IOtaUpdater
    bool ApplicationHasBeenUpdated() const final;
    void MarkApplicationAsValid() final;
    std::string GetInstructions() final;
    /// Doesn't block
    void Update(std::function<void(uint8_t)> progress) final;
    /// Stops the update. Hides the non-virtual OsThread::Stop(), which stops the thread
    void Stop() final;

    // From BaseThread
    std::optional<milliseconds> OnActivation() final;

    const std::string m_instructions;

    // Written before m_update_started is set, and only used by this thread while it is
    std::function<void(uint8_t)> m_progress;
    // Between Update() and Stop()
    std::atomic_bool m_update_started {false};
    // Of the ongoing upload. Only used by this thread
    uint8_t m_percent {0};

    bool m_updated;
};
