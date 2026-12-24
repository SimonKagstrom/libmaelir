#pragma once

#include "hal/display_extents.hh"
#include "hal/i_display_rotation.hh"

namespace hal
{

constexpr DisplayExtents
GetDisplayExtents()
{
    return {.width = 480, .height = 800};
}

constexpr Rotation
GetDisplayRotation()
{
    return Rotation::k0;
}

} // namespace hal
