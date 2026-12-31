#pragma once

#include "application_state.hh"
#include "hal/i_disk_volume.hh"
#include "pooled_thread_base.hh"

/**
 * @brief Mounts a removable volume (e.g., an SD card) when it's there, and keeps
 * AS::disk_volume::mounted up to date
 *
 * Mounted already in the constructor, so that threads started thereafter can read their files.
 * Then, the volume is unmounted when it has been removed, and mounted again when it's back.
 */
class DiskVolumeHandler : public PooledThreadBase
{
public:
    /// How often the removal of a mounted volume is checked
    static constexpr auto kPresenceCheckInterval = 10s;
    /// How often an unmounted volume is mounted again
    static constexpr auto kMountRetryInterval = 5s;

    DiskVolumeHandler(hal::IDiskVolume& volume, ApplicationState& state);

private:
    // From PooledThreadBase
    void OnStartup() final;
    std::optional<milliseconds> OnActivation() final;

    // Mount or unmount, if needed. @return when to check again
    milliseconds Check();
    bool Mount();

    hal::IDiskVolume& m_volume;
    ApplicationState& m_state;

    os::TimerHandle m_check_timer;
};
