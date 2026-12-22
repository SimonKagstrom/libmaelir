#pragma once

#include "hal/display_extents.hh"
#include "hal/i_display_rotation.hh"

namespace hal
{

constexpr auto kDisplayWidth = 800;
constexpr auto kDisplayHeight = 480;
constexpr auto kDisplayRotation = Rotation::k90;

constexpr DisplayExtents
GetDisplayExtents()
{
    return {kDisplayWidth, kDisplayHeight};
}

} // namespace hal
