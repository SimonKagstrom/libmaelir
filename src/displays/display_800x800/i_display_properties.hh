#pragma once

#include "hal/display_extents.hh"
#include "hal/i_display_rotation.hh"

namespace hal
{

constexpr auto kDisplayWidth = 800;
constexpr auto kDisplayHeight = 800;
constexpr auto kDisplayRotation = Rotation::k0;

constexpr DisplayExtents
GetDisplayExtents()
{
    return {kDisplayWidth, kDisplayHeight};
}

} // namespace hal
