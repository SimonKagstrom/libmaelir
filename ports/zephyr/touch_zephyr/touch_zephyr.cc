#include "touch_zephyr.hh"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <zephyr/input/input_touch.h>

// For all input devices, since the device is only known at runtime
INPUT_CALLBACK_DEFINE_NAMED(nullptr, TouchZephyr::OnInputEvent, nullptr, touch_zephyr);

namespace
{

std::atomic<TouchZephyr*> g_instance {nullptr};

/*
 * Clamp to the display. Values far past the end are taken as wrapped negatives, e.g., the CST816S
 * on Bangle.js 2 reports 250-255 (of 160) right at the top edge
 */
uint16_t
ToDisplay(int32_t value, int32_t size)
{
    if (value < 0 || value >= size + size / 4)
    {
        return 0;
    }

    return static_cast<uint16_t>(std::min(value, size - 1));
}

hal::DisplayExtents
GetExtents(const device* touch)
{
    // Touchscreen drivers have it first in their config, see INPUT_TOUCH_STRUCT_CHECK
    auto common = static_cast<const input_touchscreen_common_config*>(touch->config);

    if (common->output_width > 0 && common->output_height > 0)
    {
        return {static_cast<uint16_t>(common->output_width),
                static_cast<uint16_t>(common->output_height)};
    }

    return {static_cast<uint16_t>(common->screen_width),
            static_cast<uint16_t>(common->screen_height)};
}

} // namespace

// Resumed, since it's suspended at boot with CONFIG_PM_DEVICE_RUNTIME_DEFAULT_ENABLE
TouchZephyr::TouchZephyr(const device* touch, const gpio_dt_spec& irq)
    : TouchZephyr(touch, irq, PM_DEVICE_ACTION_RESUME)
{
}

TouchZephyr::TouchZephyr(const device* touch,
                         const gpio_dt_spec& irq,
                         pm_device_action start_action)
    : m_device(touch)
    , m_irq(irq)
    , m_extents(GetExtents(touch))
{
    __ASSERT(device_is_ready(touch), "Touch controller not ready");
    __ASSERT(gpio_is_ready_dt(&irq), "Touch IRQ GPIO not ready");

    [[maybe_unused]] auto previous = g_instance.exchange(this);
    __ASSERT(previous == nullptr, "Only one TouchZephyr at a time");

    RunPmAction(start_action);
}

TouchZephyr::~TouchZephyr()
{
    g_instance = nullptr;
}

ListenerCookie
TouchZephyr::AttachIrqListener(std::function<void()> on_state_changed)
{
    m_on_state_changed = std::move(on_state_changed);

    return ListenerCookie([this]() { m_on_state_changed = []() { /* NOP */ }; });
}

std::span<const hal::ITouch::Data>
TouchZephyr::GetActiveTouchData()
{
    m_touch_data.clear();

    Sample sample;
    while (m_samples.pop(sample))
    {
        // A release without a press, e.g., an interrupt without a touch
        if (!sample.pressed && !m_was_pressed)
        {
            continue;
        }

        m_touch_data.push_back({.pressed = sample.pressed,
                                .was_pressed = m_was_pressed,
                                .x = sample.x,
                                .y = sample.y});
        m_was_pressed = sample.pressed;
    }

    return m_touch_data;
}

void
TouchZephyr::Suspend()
{
    // Masked first, since the driver may reset the controller
    gpio_pin_interrupt_configure_dt(&m_irq, GPIO_INT_DISABLE);
    PowerDown();
}

void
TouchZephyr::Resume()
{
    PowerUp();

    // Drop what was left from before, e.g., a press without its release
    Sample sample;
    while (m_samples.pop(sample))
    {
    }
    m_was_pressed = false;

    gpio_pin_interrupt_configure_dt(&m_irq, GPIO_INT_EDGE_TO_ACTIVE);
}

void
TouchZephyr::PowerDown()
{
    RunPmAction(PM_DEVICE_ACTION_SUSPEND);
}

void
TouchZephyr::PowerUp()
{
    RunPmAction(PM_DEVICE_ACTION_RESUME);
}

void
TouchZephyr::RunPmAction(pm_device_action action)
{
    auto rv = pm_device_action_run(m_device, action);

    if (rv < 0 && rv != -EALREADY)
    {
        printf("Touch: PM action %d failed: %d\n", action, rv);
    }
}

void
TouchZephyr::OnInputEvent(input_event* event, void*)
{
    auto self = g_instance.load();

    if (self && event->dev == self->m_device)
    {
        self->HandleEvent(*event);
    }
}

void
TouchZephyr::HandleEvent(const input_event& event)
{
    if (event.type == INPUT_EV_ABS && event.code == INPUT_ABS_X)
    {
        m_current.x = ToDisplay(event.value, m_extents.width);
    }
    else if (event.type == INPUT_EV_ABS && event.code == INPUT_ABS_Y)
    {
        m_current.y = ToDisplay(event.value, m_extents.height);
    }
    else if (event.type == INPUT_EV_KEY && event.code == INPUT_BTN_TOUCH)
    {
        // The position is not reported on release, so the last one is kept
        m_current.pressed = event.value != 0;
    }

    if (event.sync)
    {
        // Dropped if the queue is full, i.e., the reader is far behind
        m_samples.push(m_current);
        m_on_state_changed();
    }
}
