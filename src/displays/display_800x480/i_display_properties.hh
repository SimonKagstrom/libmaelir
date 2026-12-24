#pragma once

#include "hal/display_extents.hh"
#include "hal/i_display_rotation.hh"

namespace hal
{

constexpr DisplayExtents
GetDisplayExtents()
{
    return {.width = 800, .height = 480};
}

constexpr Rotation
GetDisplayRotation()
{
    return Rotation::k90;
}

} // namespace hal
