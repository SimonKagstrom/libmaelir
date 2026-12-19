#pragma once

#include "hal/i_power_control.hh"
#include "hal/i_touch.hh"

#include <etl/queue_spsc_atomic.h>
#include <etl/vector.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/input/input.h>
#include <zephyr/pm/device.h>

/**
 * @brief A single-touch screen from Zephyr's input subsystem (CONFIG_INPUT), with the
 * hynitron,cst8xx driver
 *
 * The driver reports INPUT_ABS_X/Y and INPUT_BTN_TOUCH. Scaling, swapping and inversion into
 * display coordinates are done by the driver, from the touchscreen-common devicetree properties.
 *
 * One instance at a time. The events come from the input thread, or the driver's work queue with
 * CONFIG_INPUT_MODE_SYNCHRONOUS, and the listener is called from there.
 *
 * Suspend() masks the interrupt and turns the controller off through device power management
 * (CONFIG_PM_DEVICE), so that touches don't wake the CPU. Call it, and Resume(), from the reader's
 * thread. Both block while the driver resets the controller.
 *
 * The low-power scan uses the scan-* properties in the devicetree. SetLowPowerMode() writes to the
 * controller directly, since the driver has no call for it, and would reset the controller.
 */
class TouchZephyr final : public hal::WithPowerControl<hal::ITouch>
{
public:
    /**
     * @brief Construct from a devicetree input device, e.g. DEVICE_DT_GET(DT_NODELABEL(touch))
     *
     * @param touch the touch controller
     * @param i2c its I2C bus and address, e.g. I2C_DT_SPEC_GET(DT_NODELABEL(touch))
     * @param irq its interrupt pin, e.g. GPIO_DT_SPEC_GET(DT_NODELABEL(touch), irq_gpios)
     */
    TouchZephyr(const device* touch, const i2c_dt_spec& i2c, const gpio_dt_spec& irq);

    ~TouchZephyr() final;

    ListenerCookie AttachIrqListener(std::function<void()> on_state_changed) final;

    std::span<const hal::ITouch::Data> GetActiveTouchData() final;

    void Suspend() final;

    void Resume() final;

    /**
     * Enabled from the start, and after Resume(). Turning it off fails while the controller sleeps,
     * so call it again after a touch
     */
    void SetLowPowerMode(bool enabled) final;

    /// From the input subsystem, for all devices
    static void OnInputEvent(input_event* event, void* user_data);

private:
    static constexpr auto kMaxSamples = 16;

    struct Sample
    {
        uint16_t x;
        uint16_t y;
        bool pressed;
    };

    // In the input thread
    void HandleEvent(const input_event& event);

    void RunPmAction(pm_device_action action);

    const device* m_device;
    const i2c_dt_spec m_i2c;
    const gpio_dt_spec m_irq;

    // Built up from the events until a sync. In the input thread
    Sample m_current {};

    etl::queue_spsc_atomic<Sample, kMaxSamples> m_samples;
    std::function<void()> m_on_state_changed {[]() { /* NOP */ }};

    // In the reader's thread
    etl::vector<hal::ITouch::Data, kMaxSamples> m_touch_data;
    bool m_was_pressed {false};
    // As last written to the controller
    bool m_low_power_mode {true};
};
