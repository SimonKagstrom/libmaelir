#include "painter.hh"

#include "hal/i_display.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace
{

auto
Prepare(int32_t width, int32_t height, auto& to)
{
    int32_t from_y = 0;
    int32_t from_x = 0;

    if (to.x < 0)
    {
        from_x += -to.x;
        width += to.x;
    }
    if (to.y < 0)
    {
        from_y += -to.y;
        height += to.y;
    }

    // Width/height are reduced by clipping at negative destination coordinates.
    // The copy length should therefore start from the clipped size directly.
    int32_t row_length = width;

    to.x = std::max(static_cast<int32_t>(0), to.x);
    to.y = std::max(static_cast<int32_t>(0), to.y);
    if (to.x + row_length > hal::kDisplayWidth)
    {
        row_length = hal::kDisplayWidth - to.x;
    }
    if (row_length > width)
    {
        row_length = width;
    }

    if (to.y + height > hal::kDisplayHeight)
    {
        height = hal::kDisplayHeight - to.y;
    }

    return std::array {height, width, from_y, from_x, std::max(int32_t(0), row_length)};
}

} // namespace

namespace painter
{


void
Blit(uint16_t* frame_buffer,
     const uint16_t* src_buffer,
     uint32_t src_width,
     uint32_t src_height,
     Rect to)
{
    auto [height, width, from_y, from_x, row_length] = Prepare(src_width, src_height, to);

    for (int y = 0; y < height; ++y)
    {
        uint32_t dst_y = to.y + y;

        memcpy(&frame_buffer[dst_y * hal::kDisplayWidth + to.x],
               &src_buffer[(from_y + y) * src_width + from_x],
               row_length * sizeof(uint16_t));
    }
}

void
Blit(uint16_t* frame_buffer, const Image& image, Rect to)
{
    Blit(frame_buffer, image.Data16().data(), image.Width(), image.Height(), to);
}

void
ZoomedBlit(
    uint16_t* frame_buffer, uint32_t buffer_width, const Image& image, unsigned factor, Rect to)
{
    // height and width are unused
    auto [_0, _1, from_y, from_x, row_length] = Prepare(image.Width(), image.Height(), to);

    for (auto y = 0u; y < image.Height(); y += factor)
    {
        uint32_t dst_y = to.y + y / factor;

        if (dst_y >= hal::kDisplayHeight)
        {
            continue;
        }

        for (auto x = 0u; x < row_length * factor; x += factor)
        {
            uint32_t dst_x = to.x + x / factor;
            uint32_t src_x = from_x + x;
            uint32_t src_y = from_y + y;

            if (dst_x >= buffer_width)
            {
                continue;
            }
            if (src_x >= image.Width() || src_y >= image.Height())
            {
                continue;
            }

            auto src_color = image.Data16()[src_y * image.Width() + src_x];
            frame_buffer[dst_y * buffer_width + dst_x] = src_color;
        }
    }
}

} // namespace painter
