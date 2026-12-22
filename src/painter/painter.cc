#include "painter.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace
{

auto
Prepare(const painter::Canvas& canvas, int32_t width, int32_t height, auto& to)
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
    if (to.x + row_length > canvas.width)
    {
        row_length = canvas.width - to.x;
    }
    if (row_length > width)
    {
        row_length = width;
    }

    if (to.y + height > canvas.height)
    {
        height = canvas.height - to.y;
    }

    return std::array {height, width, from_y, from_x, std::max(int32_t(0), row_length)};
}

} // namespace

namespace painter
{


void
Blit(Canvas canvas, const uint16_t* src_buffer, uint32_t src_width, uint32_t src_height, Rect to)
{
    auto [height, width, from_y, from_x, row_length] = Prepare(canvas, src_width, src_height, to);

    for (int y = 0; y < height; ++y)
    {
        uint32_t dst_y = to.y + y;

        memcpy(&canvas.pixels[dst_y * canvas.width + to.x],
               &src_buffer[(from_y + y) * src_width + from_x],
               row_length * sizeof(uint16_t));
    }
}

void
Blit(Canvas canvas, const Image& image, Rect to)
{
    Blit(canvas, image.Data16().data(), image.Width(), image.Height(), to);
}

void
ZoomedBlit(Canvas canvas, const Image& image, unsigned factor, Rect to)
{
    // height and width are unused
    auto [_0, _1, from_y, from_x, row_length] = Prepare(canvas, image.Width(), image.Height(), to);

    for (auto y = 0u; y < image.Height(); y += factor)
    {
        uint32_t dst_y = to.y + y / factor;

        if (dst_y >= static_cast<uint32_t>(canvas.height))
        {
            continue;
        }

        for (auto x = 0u; x < row_length * factor; x += factor)
        {
            uint32_t dst_x = to.x + x / factor;
            uint32_t src_x = from_x + x;
            uint32_t src_y = from_y + y;

            if (dst_x >= static_cast<uint32_t>(canvas.width))
            {
                continue;
            }
            if (src_x >= image.Width() || src_y >= image.Height())
            {
                continue;
            }

            auto src_color = image.Data16()[src_y * image.Width() + src_x];
            canvas.pixels[dst_y * canvas.width + dst_x] = src_color;
        }
    }
}

} // namespace painter
