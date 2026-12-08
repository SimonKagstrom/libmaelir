#include "pwm_display_brightness.hh"

#include <algorithm>

PwmDisplayBrightness::PwmDisplayBrightness(hal::IPwm& pwm)
    : m_pwm(pwm)
{
}

void
PwmDisplayBrightness::SetBrightness(uint8_t percent)
{
    m_pwm.SetDutyCycle(std::min<uint8_t>(percent, 100));
}
