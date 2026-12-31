#include "ota_updater_host.hh"

#include <cstdio>
#include <utility>

OtaUpdaterHost::OtaUpdaterHost(bool updated, std::string instructions)
    : m_instructions(std::move(instructions))
    , m_updated(updated)
{
}

void
OtaUpdaterHost::StartUpload()
{
    // Context: Another thread
    if (!m_update_started)
    {
        printf("OtaUpdater: No update is accepted now\n");
        return;
    }

    // Only woken for uploads. A wakeup during one is harmless
    Awake();
}

void
OtaUpdaterHost::Update(std::function<void(uint8_t)> progress)
{
    // Context: Another thread
    m_progress = std::move(progress);
    m_update_started = true;
}

void
OtaUpdaterHost::Stop()
{
    // Context: Another thread. An ongoing upload stops at the next percent
    m_update_started = false;
}

std::optional<milliseconds>
OtaUpdaterHost::OnActivation()
{
    if (!m_update_started)
    {
        m_percent = 0;
        return std::nullopt;
    }

    m_percent++;
    m_progress(m_percent);
    if (m_percent == 100)
    {
        m_percent = 0;
        return std::nullopt;
    }

    return kPercentInterval;
}

bool
OtaUpdaterHost::ApplicationHasBeenUpdated() const
{
    return m_updated;
}

void
OtaUpdaterHost::MarkApplicationAsValid()
{
    printf("OtaUpdater: MarkApplicationAsValid\n");
    m_updated = false;
}

std::string
OtaUpdaterHost::GetInstructions()
{
    // Context: Another thread
    return m_instructions;
}
