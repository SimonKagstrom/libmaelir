#pragma once

#include "hal/i_touch.hh"

#include <etl/queue_spsc_atomic.h>
#include <etl/vector.h>
#include <zephyr/device.h>
#include <zephyr/input/input.h>

/**
 * @brief A single-touch screen from Zephyr's input subsystem (CONFIG_INPUT), e.g. the
 * hynitron,cst8xx driver
 *
 * The driver reports INPUT_ABS_X/Y and INPUT_BTN_TOUCH. Scaling, swapping and inversion into
 * display coordinates are done by the driver, from the touchscreen-common devicetree properties.
 *
 * One instance at a time. The events come from the input thread, or the driver's work queue with
 * CONFIG_INPUT_MODE_SYNCHRONOUS, and the listener is called from there.
 */
class TouchZephyr final : public hal::ITouch
{
public:
    /**
     * @brief Construct from a devicetree input device, e.g. DEVICE_DT_GET(DT_NODELABEL(touch))
     *
     * @param touch the touch controller
     */
    explicit TouchZephyr(const device* touch);

    ~TouchZephyr() final;

    ListenerCookie AttachIrqListener(std::function<void()> on_state_changed) final;

    std::span<const hal::ITouch::Data> GetActiveTouchData() final;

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

    const device* m_device;

    // Built up from the events until a sync. In the input thread
    Sample m_current {};

    etl::queue_spsc_atomic<Sample, kMaxSamples> m_samples;
    std::function<void()> m_on_state_changed {[]() { /* NOP */ }};

    // In the reader's thread
    etl::vector<hal::ITouch::Data, kMaxSamples> m_touch_data;
    bool m_was_pressed {false};
};
