#pragma once

namespace hal
{

/**
 * @brief A mountable filesystem volume, e.g., an SD card or a USB drive
 *
 * The files are thereafter accessed via Filesystem, by their paths. Removable volumes can come
 * and go, which DiskVolumeHandler handles.
 */
class IDiskVolume
{
public:
    virtual ~IDiskVolume() = default;

    /**
     * @brief Mount the volume, if it's present
     *
     * @return true if it's mounted, also if it already was
     */
    virtual bool Mount() = 0;

    /** Unmount the volume, e.g., after it has been removed. Open files become invalid */
    virtual void Unmount() = 0;

    virtual bool IsMounted() const = 0;

    /**
     * @brief Check that the mounted volume is still there, e.g., by a card-detect pin or a
     * status command. Should be cheap, since it's polled. Only called when mounted
     */
    virtual bool IsPresent() = 0;
};

} // namespace hal
