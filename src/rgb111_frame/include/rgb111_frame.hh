#pragma once

#include "debug_assert.hh"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <etl/bitset.h>
#include <numeric>
#include <span>
#include <type_traits>

/**
 * A frame in packed 3-bit color, for memory LCDs.
 *
 * 8 pixels are packed in 3 bytes: red, green and blue of each pixel, starting with the MSB of the
 * first byte. Starts out black.
 *
 * The rows are stored in any order, so that ShiftRows() doesn't need to copy them. Each starts
 * with a header, e.g., with its row address, which the display uses to put it in place. So the
 * headers must be updated after a shift.
 *
 * Keeps track of the rows which were written or moved, which are the ones to send.
 *
 * @tparam Width in pixels, a multiple of 8
 * @tparam Height in pixels
 * @tparam HeaderBytes room before the pixels of each row
 */
template <uint32_t Width, uint32_t Height, uint32_t HeaderBytes = 0>
class Rgb111Frame
{
public:
    static_assert(Width % 8 == 0, "8 pixels are packed into 3 bytes");

    static constexpr uint32_t kPixelBytes = Width * 3 / 8;
    static constexpr uint32_t kRowBytes = HeaderBytes + kPixelBytes;

    using Header = std::array<uint8_t, HeaderBytes>;

    Rgb111Frame()
    {
        std::iota(m_row_mapping.begin(), m_row_mapping.end(), 0);
    }

    /**
     * @brief Set the header of each row
     *
     * @param make_header called with the y position of each row, returns its Header
     */
    void SetHeaders(auto&& make_header)
    {
        for (auto y = 0u; y < Height; ++y)
        {
            const Header header = make_header(y);

            std::ranges::copy(header, RowData(y));
        }
    }

    /** @brief Write full rows. The top bit of each component is used */
    void WriteRgb565Rows(uint32_t y, uint32_t height, const uint16_t* rgb565)
    {
        debug_assert(y + height <= Height);

        for (auto row = y; row < y + height; ++row)
        {
            auto dst = RowData(row) + HeaderBytes;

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
            m_changed_rows.set(m_row_mapping[row]);
        }
    }

    /** @brief Write full rows, packed as above and without headers */
    void WriteRgb111Rows(uint32_t y, uint32_t height, const uint8_t* rgb111)
    {
        debug_assert(y + height <= Height);

        for (auto row = y; row < y + height; ++row)
        {
            std::copy_n(rgb111, kPixelBytes, RowData(row) + HeaderBytes);
            m_changed_rows.set(m_row_mapping[row]);
            rgb111 += kPixelBytes;
        }
    }

    /**
     * @brief Move rows without copying them
     *
     * Afterwards, rows y + distance .. y + distance + height - 1 have the contents of y .. y +
     * height - 1 had, and are marked as changed. The rows which these leave, between the old and
     * new position, have undefined contents and must be written. The others are unchanged.
     *
     * @param y the first row to move
     * @param height the number of rows
     * @param distance down if positive, up if negative. The rows must stay within the frame
     */
    void ShiftRows(uint32_t y, uint32_t height, int32_t distance)
    {
        const auto to = static_cast<int32_t>(y) + distance;

        debug_assert(y + height <= Height);
        debug_assert(to >= 0 && static_cast<uint32_t>(to) + height <= Height);

        if (height == 0 || distance == 0)
        {
            return;
        }

        // The rows that are overwritten take the place of those which leave
        const auto mapping = m_row_mapping.begin();
        if (distance > 0)
        {
            std::rotate(mapping + y, mapping + y + height, mapping + to + height);
        }
        else
        {
            std::rotate(mapping + to, mapping + y, mapping + y + height);
        }

        // Sent to their new place
        for (auto row = to; row < to + static_cast<int32_t>(height); ++row)
        {
            m_changed_rows.set(m_row_mapping[row]);
        }
    }

    /** @return the color of a pixel, red << 2 | green << 1 | blue */
    uint32_t GetPixel(uint32_t x, uint32_t y) const
    {
        debug_assert(x < Width && y < Height);

        return GetPixel(std::span<const uint8_t, kRowBytes>(RowData(y), kRowBytes), x);
    }

    /** @return the color of a pixel in a row from GetData(), header included */
    static uint32_t GetPixel(std::span<const uint8_t, kRowBytes> row, uint32_t x)
    {
        debug_assert(x < Width);

        const auto src = row.begin() + HeaderBytes + x / 8 * 3;
        const uint32_t bits = src[0] << 16 | src[1] << 8 | src[2];

        return (bits >> (21 - x % 8 * 3)) & 0b111;
    }

    /** @return the pixels of a row on screen, packed as for WriteRgb111Rows() */
    std::span<const uint8_t, kPixelBytes> GetRowPixels(uint32_t y) const
    {
        debug_assert(y < Height);

        return std::span<const uint8_t, kPixelBytes>(RowData(y) + HeaderBytes, kPixelBytes);
    }

    /** @return all rows with their headers, in the order they are stored in */
    std::span<const uint8_t, Height * kRowBytes> GetData() const
    {
        return m_data;
    }

    /**
     * @brief Go through the rows written or shifted since the last ClearChangedRows()
     *
     * @param on_rows called with a span of consecutive stored rows with their headers, i.e., in
     * any order on screen
     */
    void ForEachChangedRows(auto&& on_rows) const
    {
        auto first = m_changed_rows.find_first(true);

        while (first != m_changed_rows.npos)
        {
            // npos if the run reaches the last row
            const auto end = std::min<size_t>(m_changed_rows.find_next(false, first), Height);

            on_rows(GetData().subspan(first * kRowBytes, (end - first) * kRowBytes));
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

    uint8_t* RowData(uint32_t y)
    {
        return m_data.data() + m_row_mapping[y] * kRowBytes;
    }

    const uint8_t* RowData(uint32_t y) const
    {
        return m_data.data() + m_row_mapping[y] * kRowBytes;
    }

    using RowIndex = std::conditional_t<Height <= 256, uint8_t, uint16_t>;

    std::array<uint8_t, Height * kRowBytes> m_data {};
    // The stored row of each row on screen
    std::array<RowIndex, Height> m_row_mapping;
    // By stored row
    etl::bitset<Height, uint32_t> m_changed_rows;
};
