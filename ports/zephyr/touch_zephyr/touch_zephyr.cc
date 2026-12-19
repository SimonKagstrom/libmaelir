#include "touch_zephyr.hh"

#include "i_display_properties.hh"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>

// For all input devices, since the device is only known at runtime
INPUT_CALLBACK_DEFINE_NAMED(nullptr, TouchZephyr::OnInputEvent, nullptr, touch_zephyr);

namespace
{

// CST8xx: non-zero stays out of the low-power scan
constexpr uint8_t kDisAutoSleep = 0xfe;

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

} // namespace

TouchZephyr::TouchZephyr(const device* touch, const i2c_dt_spec& i2c, const gpio_dt_spec& irq)
    : m_device(touch)
    , m_i2c(i2c)
    , m_irq(irq)
{
    __ASSERT(device_is_ready(touch), "Touch controller not ready");
    __ASSERT(gpio_is_ready_dt(&irq), "Touch IRQ GPIO not ready");

    [[maybe_unused]] auto previous = g_instance.exchange(this);
    __ASSERT(previous == nullptr, "Only one TouchZephyr at a time");

    // The low-power scan. Already done at boot with CONFIG_PM_DEVICE_RUNTIME_DEFAULT_ENABLE
    RunPmAction(PM_DEVICE_ACTION_SUSPEND);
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
    // Masked first, since the driver resets the controller on each action
    gpio_pin_interrupt_configure_dt(&m_irq, GPIO_INT_DISABLE);

    // Already in the PM suspended state, which is the low-power scan
    RunPmAction(PM_DEVICE_ACTION_TURN_OFF);
}

void
TouchZephyr::Resume()
{
    // To the low-power scan. RESUME would reset it to the controller's defaults
    RunPmAction(PM_DEVICE_ACTION_TURN_ON);
    m_low_power_mode = true;

    // Drop what was left from before, e.g., a press without its release
    Sample sample;
    while (m_samples.pop(sample))
    {
    }
    m_was_pressed = false;

    gpio_pin_interrupt_configure_dt(&m_irq, GPIO_INT_EDGE_TO_ACTIVE);
}

void
TouchZephyr::SetLowPowerMode(bool enabled)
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
        m_current.x = ToDisplay(event.value, hal::kDisplayWidth);
    }
    else if (event.type == INPUT_EV_ABS && event.code == INPUT_ABS_Y)
    {
        m_current.y = ToDisplay(event.value, hal::kDisplayHeight);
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
