#include "pwm_zephyr.hh"

#include <algorithm>
#include <zephyr/pm/device_runtime.h>

PwmZephyr::PwmZephyr(const pwm_dt_spec& pwm)
    : m_pwm(pwm)
{
    __ASSERT(pwm_is_ready_dt(&m_pwm), "PWM not ready");

    // A suspended device is off, otherwise turn it off
    if (!pm_device_runtime_is_enabled(m_pwm.dev))
    {
        pwm_set_pulse_dt(&m_pwm, 0);
    }
}

PwmZephyr::~PwmZephyr()
{
    SetDutyCycle(0);
}

void
PwmZephyr::SetDutyCycle(uint8_t percent)
{
    percent = std::min<uint8_t>(percent, 100);

    // Setting the same value restarts the PWM sequence, so skip it
    if (percent == m_percent)
    {
        return;
    }

    if (m_percent == 0)
    {
        [[maybe_unused]] auto rv = pm_device_runtime_get(m_pwm.dev);
        __ASSERT(rv == 0, "PWM resume failed: %d", rv);
    }

    // Exactly the period for 100%, which the driver drives constantly
    const uint32_t pulse = percent == 100 ? m_pwm.period : m_pwm.period / 100 * percent;
    [[maybe_unused]] auto rv = pwm_set_pulse_dt(&m_pwm, pulse);
    __ASSERT(rv == 0, "PWM set failed: %d", rv);

    if (percent == 0)
    {
        rv = pm_device_runtime_put(m_pwm.dev);
        __ASSERT(rv == 0, "PWM suspend failed: %d", rv);
    }

    m_percent = percent;
}
