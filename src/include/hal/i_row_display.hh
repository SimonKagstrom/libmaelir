#pragma once

#include "i_display_rotation.hh"

#include <cstdint>
#include <optional>

namespace hal
{
class IRowDisplay
{
public:
    virtual ~IRowDisplay() = default;

    /** @brief Write full rows */
    virtual void WriteRgb565Rows(uint16_t y, uint16_t height, const uint16_t* rgb565) = 0;

    /**
     * @brief Write full rows in packed 3-bit color, 8 pixels in 3 bytes.
     *
     * Red, green and blue of each pixel, starting with the MSB of the first byte
     */
    virtual void WriteRgb111Rows(uint16_t y, uint16_t height, const uint8_t* rgb111) = 0;

    /**
     * @brief Move rows, which is cheaper than redrawing them
     *
     * Afterwards, rows y + distance .. y + distance + height - 1 show what y .. y + height - 1
     * did. The rows which these leave, between the old and new position, must be redrawn. The
     * others are unchanged.
     *
     * @param y the first row to move
     * @param height the number of rows
     * @param distance down if positive, up if negative. The rows must stay within the display
     */
    virtual void ShiftRows(uint16_t y, uint16_t height, int16_t distance) = 0;

    // Inspired by SDL2
    virtual void Flip() = 0;

    void Enable()
    {
        SetActive(true);
    }

    void Disable()
    {
        SetActive(false);
    }

protected:
    virtual void SetActive(bool active) = 0;
};

} // namespace hal
