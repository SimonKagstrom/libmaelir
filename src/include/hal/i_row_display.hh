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

    // Later, a native 4-bit or 3-bit row-writer can be added
    virtual void WriteRgb565Rows(uint16_t y, uint16_t height, const uint16_t* rgb565) = 0;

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
