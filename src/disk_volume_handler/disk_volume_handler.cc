#include "disk_volume_handler.hh"

DiskVolumeHandler::DiskVolumeHandler(hal::IDiskVolume& volume, ApplicationState& state)
    : m_volume(volume)
    , m_state(state)
{
    Mount();
}

void
DiskVolumeHandler::OnStartup()
{
    const auto first = m_volume.IsMounted() ? kPresenceCheckInterval : kMountRetryInterval;

    m_check_timer = StartTimer(first, [this]() { return Check(); });
}

std::optional<milliseconds>
DiskVolumeHandler::OnActivation()
{
    return std::nullopt;
}

milliseconds
DiskVolumeHandler::Check()
{
    if (!m_volume.IsMounted())
    {
        return Mount() ? kPresenceCheckInterval : kMountRetryInterval;
    }

    if (!m_volume.IsPresent())
    {
        m_volume.Unmount();
        m_state.Set<AS::disk_volume::mounted>(false);

        // Possibly re-inserted already
        return Mount() ? kPresenceCheckInterval : kMountRetryInterval;
    }

    return kPresenceCheckInterval;
}

bool
DiskVolumeHandler::Mount()
{
    const auto mounted = m_volume.Mount();

    m_state.Set<AS::disk_volume::mounted>(mounted);

    return mounted;
}
