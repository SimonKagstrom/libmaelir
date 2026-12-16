#pragma once

#include "debug_assert.hh"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <etl/bitset.h>
#include <span>

/**
 * A frame in packed 3-bit color, which keeps track of the rows that changed. For memory LCDs, where
 * only those need to be sent.
 *
 * 8 pixels are packed in 3 bytes: red, green and blue of each pixel, starting with the MSB of the
 * first byte. Starts out black, without changed rows.
 *
 * @tparam Width in pixels, a multiple of 8
 * @tparam Height in pixels
 * @tparam HeaderBytes room before the pixels of each row, e.g., for a row address
 */
template <uint32_t Width, uint32_t Height, uint32_t HeaderBytes = 0>
class Rgb111Frame
{
public:
    static_assert(Width % 8 == 0, "8 pixels are packed into 3 bytes");

    static constexpr uint32_t kPixelBytes = Width * 3 / 8;
    static constexpr uint32_t kRowBytes = HeaderBytes + kPixelBytes;

    /** @brief Set the header of a row. Doesn't mark it as changed */
    void SetHeader(uint32_t y, std::span<const uint8_t, HeaderBytes> header)
    {
        debug_assert(y < Height);

        std::ranges::copy(header, m_data.begin() + y * kRowBytes);
    }

    /** @brief Write full rows. The top bit of each component is used */
    void WriteRgb565Rows(uint32_t y, uint32_t height, const uint16_t* rgb565)
    {
        debug_assert(y + height <= Height);

        std::array<uint8_t, kPixelBytes> packed;

        for (auto row = y; row < y + height; ++row)
        {
            auto dst = packed.begin();

            for (auto x = 0u; x < Width; x += 8)
            {
                uint32_t bits = 0;

                for (auto i = 0u; i < 8; ++i)
                {
                    bits = (bits << 3) | ToRgb111(*rgb565++);
                }
                *dst++ = bits >> 16;
                *dst++ = bits >> 8;
                *dst++ = bits;
            }

            WriteRow(row, packed.data());
        }
    }

    /** @brief Write full rows, packed as above and without headers */
    void WriteRgb111Rows(uint32_t y, uint32_t height, const uint8_t* rgb111)
    {
        debug_assert(y + height <= Height);

        for (auto row = y; row < y + height; ++row)
        {
            WriteRow(row, rgb111);
            rgb111 += kPixelBytes;
        }
    }

    /** @return the color of a pixel, red << 2 | green << 1 | blue */
    uint32_t GetPixel(uint32_t x, uint32_t y) const
    {
        debug_assert(x < Width && y < Height);

        const auto src = m_data.begin() + y * kRowBytes + HeaderBytes + x / 8 * 3;
        const uint32_t bits = src[0] << 16 | src[1] << 8 | src[2];

        return (bits >> (21 - x % 8 * 3)) & 0b111;
    }

    /** @return the data of consecutive rows, including the headers */
    std::span<const uint8_t> GetRows(uint32_t y, uint32_t height) const
    {
        debug_assert(y + height <= Height);

        return std::span(m_data).subspan(y * kRowBytes, height * kRowBytes);
    }

    /**
     * @brief Go through the rows which have changed since the last ClearChangedRows()
     *
     * @param on_rows called with (y, height) for each run of consecutive changed rows
     */
    void ForEachChangedRows(auto&& on_rows) const
    {
        auto first = m_changed_rows.find_first(true);

        while (first != m_changed_rows.npos)
        {
            // npos if the run reaches the last row
            const auto end = std::min<size_t>(m_changed_rows.find_next(false, first), Height);

            on_rows(static_cast<uint32_t>(first), static_cast<uint32_t>(end - first));
            first = m_changed_rows.find_next(true, end);
        }
    }

    void ClearChangedRows()
    {
        m_changed_rows.reset();
    }

private:
    static constexpr uint32_t ToRgb111(uint32_t rgb565)
    {
        return ((rgb565 >> 13) & 0b100) | ((rgb565 >> 9) & 0b010) | ((rgb565 >> 4) & 0b001);
    }

    void WriteRow(uint32_t y, const uint8_t* pixels)
    {
        auto row = m_data.begin() + y * kRowBytes + HeaderBytes;

        if (!std::equal(pixels, pixels + kPixelBytes, row))
        {
            std::copy_n(pixels, kPixelBytes, row);
            m_changed_rows.set(y);
        }
    }

    std::array<uint8_t, Height * kRowBytes> m_data {};
    etl::bitset<Height, uint32_t> m_changed_rows;
};
