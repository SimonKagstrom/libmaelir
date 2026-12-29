#include "ota_updater_host.hh"

#include "time.hh"

// Horror!
bool g_upgrade_started;

OtaUpdaterHost::OtaUpdaterHost(bool updated)
    : m_updated(updated)
{
}


void
OtaUpdaterHost::Update(std::function<void(uint8_t)> progress)
{
    while (!g_upgrade_started)
    {
        os::Sleep(50ms);
    }

    for (auto perc = 0; perc <= 100; ++perc)
    {
        progress(perc);
        os::Sleep(50ms);
    }
}

void
OtaUpdaterHost::Stop()
{
    // Update() blocks until it's done, so there's nothing to stop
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
    return "Go to http://localhost\nand upload the firmware file";
}
