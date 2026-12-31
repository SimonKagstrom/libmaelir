#pragma once

#include "../i_disk_volume.hh"
#include "test.hh"

class MockDiskVolume : public hal::IDiskVolume
{
public:
    MAKE_MOCK0(Mount, bool(), override);
    MAKE_MOCK0(Unmount, void(), override);
    MAKE_CONST_MOCK0(IsMounted, bool(), override);
    MAKE_MOCK0(IsPresent, bool(), override);
};
