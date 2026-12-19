#include "touch_cst8xx.hh"

#include <cstdio>

namespace
{

// Non-zero stays out of the low-power scan
constexpr uint8_t kDisAutoSleep = 0xfe;

} // namespace

// Already suspended at boot with CONFIG_PM_DEVICE_RUNTIME_DEFAULT_ENABLE
TouchCst8xx::TouchCst8xx(const device* touch, const i2c_dt_spec& i2c, const gpio_dt_spec& irq)
    : TouchZephyr(touch, irq, PM_DEVICE_ACTION_SUSPEND)
    , m_i2c(i2c)
{
}

void
TouchCst8xx::SetLowPowerMode(bool enabled)
{
    if (enabled == m_low_power_mode)
    {
        return;
    }

    auto rv = i2c_reg_write_byte_dt(&m_i2c, kDisAutoSleep, enabled ? 0 : 1);
    if (rv < 0)
    {
        // Expected if it's asleep, where it doesn't respond
        printf("Touch: low-power mode %s failed: %d\n", enabled ? "on" : "off", rv);

        if (!enabled)
        {
            // Retried on the next call
            return;
        }

        // Don't leave it at full rate. This resets it, and applies the low-power scan
        RunPmAction(PM_DEVICE_ACTION_RESUME);
        RunPmAction(PM_DEVICE_ACTION_SUSPEND);
    }

    m_low_power_mode = enabled;
}

void
TouchCst8xx::PowerDown()
{
    RunPmAction(PM_DEVICE_ACTION_TURN_OFF);
}

void
TouchCst8xx::PowerUp()
{
    // To the low-power scan. RESUME would reset it to the controller's defaults
    RunPmAction(PM_DEVICE_ACTION_TURN_ON);
    m_low_power_mode = true;
}
