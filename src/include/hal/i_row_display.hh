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
