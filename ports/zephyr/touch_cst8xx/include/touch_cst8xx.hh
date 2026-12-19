#pragma once

#include "touch_zephyr.hh"

#include <zephyr/drivers/i2c.h>

/**
 * @brief A Hynitron CST8xx touch screen, with Zephyr's hynitron,cst8xx driver
 *
 * Kept in the PM suspended state while in use. For this driver, that's the controller's low-power
 * scan when not touched (with the scan-* properties in the devicetree), which still interrupts on
 * touch. Suspend() is the controller's deep sleep.
 *
 * SetLowPowerMode() selects if the low-power scan is used. It writes to the controller directly,
 * since the driver has no call for it, and resets the controller on each PM action.
 */
class TouchCst8xx final : public TouchZephyr
{
public:
    /**
     * @brief Construct from the devicetree node
     *
     * @param touch the touch controller, e.g. DEVICE_DT_GET(DT_NODELABEL(touch))
     * @param i2c its I2C bus and address, e.g. I2C_DT_SPEC_GET(DT_NODELABEL(touch))
     * @param irq its interrupt pin, e.g. GPIO_DT_SPEC_GET(DT_NODELABEL(touch), irq_gpios)
     */
    TouchCst8xx(const device* touch, const i2c_dt_spec& i2c, const gpio_dt_spec& irq);

    /**
     * Enabled from the start, and after Resume(). Turning it off fails while the controller sleeps,
     * so call it again after a touch
     */
    void SetLowPowerMode(bool enabled) final;

private:
    void PowerDown() final;

    void PowerUp() final;

    const i2c_dt_spec m_i2c;

    // As last written to the controller
    bool m_low_power_mode {true};
};
