#pragma once

#include "hal/display_extents.hh"

#include <cstdint>
#include <type_traits>

namespace cs
{

// Cohen-Sutherland region codes
constexpr int kInside = 0b0000;
constexpr int kLeft = 0b0001;
constexpr int kRight = 0b0010;
constexpr int kBottom = 0b0100;
constexpr int kTop = 0b1000;

/** @brief The region code of (x, y) relative to the area 0..width - 1, 0..height - 1 */
int
ComputeRegionCode(hal::DisplayExtents bounds, auto x, auto y)
{
    const int32_t right = bounds.width - 1;
    const int32_t top = bounds.height - 1;
    int code = kInside;

    if (x < 0)
    {
        code |= kLeft;
    }
    else if (x > right)
    {
        code |= kRight;
    }
    if (y < 0)
    {
        code |= kBottom;
    }
    else if (y > top)
    {
        code |= kTop;
    }

    return code;
}

/** @brief Check if (x, y) is within @a bounds */
bool
PointInside(hal::DisplayExtents bounds, auto x, auto y)
{
    return ComputeRegionCode(bounds, x, y) == kInside;
}

/**
 * @brief Clip the line between (x0, y0) and (x1, y1) to @a bounds
 *
 * @return true if some of the line is within the bounds, with the end points moved inside.
 * Otherwise false, and the end points may have been moved
 */
bool
ClipLine(hal::DisplayExtents bounds, auto& x0, auto& y0, auto& x1, auto& y1)
{
    const int32_t right = bounds.width - 1;
    const int32_t top = bounds.height - 1;
    auto code0 = ComputeRegionCode(bounds, x0, y0);
    auto code1 = ComputeRegionCode(bounds, x1, y1);
    bool accept = false;

    while (true)
    {
        if ((code0 | code1) == 0)
        {
            // Both endpoints are inside
            accept = true;
            break;
        }
        else if (code0 & code1)
        {
            // Both endpoints share an outside region, so the line is outside
            break;
        }
        else
        {
            // Some segment of the line is inside
            auto code_out = code1 > code0 ? code1 : code0;
            std::decay_t<decltype(x0)> x, y;

            if (code_out & kTop)
            {
                x = x0 + (x1 - x0) * (top - y0) / (y1 - y0);
                y = top;
            }
            else if (code_out & kBottom)
            {
                x = x0 + (x1 - x0) * (0 - y0) / (y1 - y0);
                y = 0;
            }
            else if (code_out & kRight)
            {
                y = y0 + (y1 - y0) * (right - x0) / (x1 - x0);
                x = right;
            }
            else // kLeft
            {
                y = y0 + (y1 - y0) * (0 - x0) / (x1 - x0);
                x = 0;
            }

            if (code_out == code0)
            {
                x0 = x;
                y0 = y;
                code0 = ComputeRegionCode(bounds, x0, y0);
            }
            else
            {
                x1 = x;
                y1 = y;
                code1 = ComputeRegionCode(bounds, x1, y1);
            }
        }
    }

    return accept;
}

} // namespace cs
