#pragma once

#include <cstdint>

namespace hal
{

class IPwm
{
public:
    virtual ~IPwm() = default;

    /**
     * @brief Set the duty cycle, i.e., the share of the period the output is active
     *
     * 0% and 100% drive the output constantly inactive and active.
     *
     * @param percent the duty cycle, 0-100. Larger values are treated as 100
     */
    virtual void SetDutyCycle(uint8_t percent) = 0;
};

} // namespace hal
