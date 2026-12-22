#pragma once

#include "hal/display_extents.hh"
#include "hal/i_power_control.hh"
#include "hal/i_touch.hh"

#include <etl/queue_spsc_atomic.h>
#include <etl/vector.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/input/input.h>
#include <zephyr/pm/device.h>

/**
 * @brief A single-touch screen from Zephyr's input subsystem (CONFIG_INPUT)
 *
 * The driver reports INPUT_ABS_X/Y and INPUT_BTN_TOUCH. Scaling, swapping and inversion into
 * display coordinates are done by the driver, from the touchscreen-common devicetree properties.
 * The coordinates are clamped to the display size from these, i.e., the display phandle or
 * output-width/height, or else screen-width/height.
 *
 * One instance at a time. The events come from the input thread, or the driver's work queue with
 * CONFIG_INPUT_MODE_SYNCHRONOUS, and the listener is called from there.
 *
 * Suspend() masks the interrupt and suspends the controller through device power management
 * (CONFIG_PM_DEVICE), so that touches don't wake the CPU. Call it, and Resume(), from the reader's
 * thread. Both can block while the driver changes the power state.
 *
 * Inherit from this for controllers which need more than that, e.g., TouchCst8xx.
 */
class TouchZephyr : public hal::WithPowerControl<hal::ITouch>
{
public:
    /**
     * @brief Construct from a devicetree input device, e.g. DEVICE_DT_GET(DT_NODELABEL(touch))
     *
     * @param touch the touch controller
     * @param irq its interrupt pin, e.g. GPIO_DT_SPEC_GET(DT_NODELABEL(touch), irq_gpios)
     */
    TouchZephyr(const device* touch, const gpio_dt_spec& irq);

    ~TouchZephyr() override;

    ListenerCookie AttachIrqListener(std::function<void()> on_state_changed) final;

    std::span<const hal::ITouch::Data> GetActiveTouchData() final;

    void Suspend() final;

    void Resume() final;

    /// From the input subsystem, for all devices
    static void OnInputEvent(input_event* event, void* user_data);

protected:
    /// With another PM action than PM_DEVICE_ACTION_RESUME to start the controller
    TouchZephyr(const device* touch, const gpio_dt_spec& irq, pm_device_action start_action);

    /// The PM actions for Suspend(), with the interrupt masked
    virtual void PowerDown();

    /// The PM actions for Resume(), with the interrupt masked
    virtual void PowerUp();

    void RunPmAction(pm_device_action action);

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

    const device* m_device;
    const gpio_dt_spec m_irq;
    const hal::DisplayExtents m_extents;

    // Built up from the events until a sync. In the input thread
    Sample m_current {};

    etl::queue_spsc_atomic<Sample, kMaxSamples> m_samples;
    std::function<void()> m_on_state_changed {[]() { /* NOP */ }};

    // In the reader's thread
    etl::vector<hal::ITouch::Data, kMaxSamples> m_touch_data;
    bool m_was_pressed {false};
};
