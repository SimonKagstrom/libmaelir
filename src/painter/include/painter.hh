#pragma once

#include "bresenham.hh"
#include "debug_assert.hh"
#include "image.hh"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <utility>

namespace painter
{

enum class LineStyle
{
    kSolid,
    kDashed,

    kValueCount,
};

struct Rect
{
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
};

/** @brief An RGB565 frame buffer to draw on, with rows of @a width pixels */
struct Canvas
{
    uint16_t* pixels;
    int32_t width;
    int32_t height;
};

void
Blit(Canvas canvas, const uint16_t* src_buffer, uint32_t src_width, uint32_t src_height, Rect to);

void Blit(Canvas canvas, const Image& image, Rect to);

void ZoomedBlit(Canvas canvas, const Image& image, unsigned factor, Rect to);


// The line itself is assumed to be clipped to the canvas, but the thickness can extend outside
template <typename PointType, uint16_t thickness>
inline void
DrawClippedLine(Canvas canvas, PointType from, PointType to, uint16_t color)
{
    static_assert(thickness > 0, "Thickness must be at least 1");

    // The pixels of a point are offset by kFirst..kLast across the line
    constexpr auto kFirst = -static_cast<int>(thickness) / 2;
    constexpr auto kLast = (static_cast<int>(thickness) + 1) / 2 - 1;

    auto bresenham = Bresenham<PointType>(from, to);
    auto [dx, dy] = bresenham.GetWidthSlope();
    // One pixel across the line in the frame buffer
    const auto step = dy * canvas.width + dx;

    for (auto& point : bresenham)
    {
        // The common case, the whole width is within the canvas (conservatively in both directions)
        if (point.x + kFirst >= 0 && point.x + kLast < canvas.width && point.y + kFirst >= 0 &&
            point.y + kLast < canvas.height)
        {
            auto pixel =
                &canvas.pixels[(point.y + kFirst * dy) * canvas.width + point.x + kFirst * dx];

            for (auto i = 0; i < thickness; ++i)
            {
                pixel[i * step] = color;
            }
            continue;
        }

        // Near the edges
        for (auto i = kFirst; i <= kLast; ++i)
        {
            auto x = point.x + dx * i;
            auto y = point.y + dy * i;

            if (x < 0 || x >= canvas.width || y < 0 || y >= canvas.height)
            {
                continue;
            }
            canvas.pixels[y * canvas.width + x] = color;
        }
    }
}

// Covers the same pixels across as DrawClippedLine with the same thickness, so it can be used
// for round joints between lines. The center can be anywhere, the circle is clipped to the canvas
template <typename PointType, uint16_t diameter>
inline void
DrawFilledCircle(Canvas canvas, PointType center, uint16_t color)
{
    static_assert(diameter > 0, "Diameter must be at least 1");

    constexpr auto kFirst = -static_cast<int>(diameter) / 2;
    constexpr auto kLast = (static_cast<int>(diameter) + 1) / 2 - 1;

    // The first and last x offset for each row. Doubled coordinates keep the center exact for
    // even diameters, where it's between two pixels
    constexpr auto kSpans = []() {
        constexpr auto kDoubledCenter = kFirst + kLast;
        constexpr auto kRadiusSquared = static_cast<int>(diameter) * static_cast<int>(diameter);

        std::array<std::pair<int, int>, diameter> spans {};
        for (auto row = 0; row < static_cast<int>(diameter); ++row)
        {
            const auto dy = 2 * (kFirst + row) - kDoubledCenter;
            auto first = kFirst;

            while ((2 * first - kDoubledCenter) * (2 * first - kDoubledCenter) + dy * dy >
                   kRadiusSquared)
            {
                first++;
            }
            // Symmetric around the center
            spans[row] = {first, kDoubledCenter - first};
        }

        return spans;
    }();

    for (auto row = 0; row < static_cast<int>(diameter); ++row)
    {
        const auto y = static_cast<int>(center.y) + kFirst + row;
        if (y < 0 || y >= canvas.height)
        {
            continue;
        }

        const auto x0 = std::max(static_cast<int>(center.x) + kSpans[row].first, 0);
        const auto x1 = std::min(static_cast<int>(center.x) + kSpans[row].second,
                                 static_cast<int>(canvas.width) - 1);
        if (x0 > x1)
        {
            continue;
        }

        auto line = &canvas.pixels[y * canvas.width];
        std::fill(line + x0, line + x1 + 1, color);
    }
}

template <typename PointType, uint16_t thickness>
inline void
DrawClippedVerticalLine(Canvas canvas, PointType from, decltype(PointType::y) to_y, uint16_t color)
{
    uint16_t line[16];

    if (to_y < from.y)
    {
        std::swap(from.y, to_y);
    }

    to_y = std::clamp(to_y,
                      static_cast<decltype(PointType::y)>(0),
                      static_cast<decltype(PointType::y)>(canvas.height - 1));

    // TODO for the future: Handle lines above 16 in a good way
    static_assert(thickness <= 16, "Thickness must be <= 16 for now");
    if constexpr (thickness > 1)
    {
        // Copy pre-filled lines
        std::fill(line, line + thickness, color);

        for (int y = from.y; y <= to_y; ++y)
        {
            memcpy(&canvas.pixels[y * canvas.width + from.x], line, thickness * sizeof(uint16_t));
        }
    }
    else
    {
        for (int x = from.x; x < from.x + thickness; ++x)
        {
            for (int y = from.y; y <= to_y; ++y)
            {
                canvas.pixels[y * canvas.width + x] = color;
            }
        }
    }
}

template <typename PointType, uint16_t thickness, LineStyle style = LineStyle::kSolid>
inline void
DrawClippedHorizontalLine(Canvas canvas,
                          PointType from,
                          decltype(PointType::x) to_x,
                          uint16_t color)
{
    // Assumed to be clipped, panic if not
    debug_assert(from.y >= 0 && from.y < canvas.height);
    debug_assert(to_x >= 0 && to_x < canvas.width);

    for (auto y = from.y; y < from.y + thickness; ++y)
    {
        for (auto x = from.x; x <= to_x; ++x)
        {
            if constexpr (style == LineStyle::kDashed)
            {
                if ((x - from.x) % 8 < 4)
                {
                    continue;
                }
            }

            canvas.pixels[y * canvas.width + x] = color;
        }
    }
}

} // namespace painter
