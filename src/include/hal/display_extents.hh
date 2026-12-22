#pragma once

#include <cstdint>

namespace hal
{

/** @brief The size of a display or frame buffer, in pixels */
struct DisplayExtents
{
    uint16_t width;
    uint16_t height;

    bool operator==(const DisplayExtents& other) const = default;
};

} // namespace hal
