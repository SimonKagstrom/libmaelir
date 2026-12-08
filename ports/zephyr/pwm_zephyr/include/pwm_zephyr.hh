#pragma once

#include "hal/i_pwm.hh"

#include <zephyr/drivers/pwm.h>

class PwmZephyr : public hal::IPwm
{
public:
    /**
     * @brief Construct from a devicetree PWM, e.g. PWM_DT_SPEC_GET_BY_NAME(node, name)
     *
     * Starts at 0%. With runtime PM, the PWM device is only resumed while the duty cycle is
     * above 0%, so the pin is in its "sleep" pinctrl state when off.
     *
     * @param pwm the PWM. The period and polarity come from its devicetree flags
     */
    explicit PwmZephyr(const pwm_dt_spec& pwm);

    ~PwmZephyr() override;

    void SetDutyCycle(uint8_t percent) final;

private:
    const pwm_dt_spec m_pwm;
    uint8_t m_percent {0};
};
