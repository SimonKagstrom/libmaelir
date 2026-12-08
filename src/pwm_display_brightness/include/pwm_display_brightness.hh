#pragma once

#include "hal/i_display_brightness.hh"
#include "hal/i_pwm.hh"

/// A backlight driven by a PWM, with the brightness as the duty cycle
class PwmDisplayBrightness : public hal::IDisplayBrightness
{
public:
    explicit PwmDisplayBrightness(hal::IPwm& pwm);

    void SetBrightness(uint8_t percent) final;

private:
    hal::IPwm& m_pwm;
};
