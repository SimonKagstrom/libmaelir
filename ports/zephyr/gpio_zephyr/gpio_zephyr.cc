#include "gpio_zephyr.hh"

GpioZephyr::GpioZephyr(const gpio_dt_spec& pin, Direction direction)
    : m_pin(pin)
{
    gpio_pin_configure_dt(&m_pin,
                          direction == Direction::kOutput ? GPIO_OUTPUT_INACTIVE : GPIO_INPUT);
}

bool
GpioZephyr::GetState() const
{
    return gpio_pin_get_dt(&m_pin) > 0;
}

void
GpioZephyr::SetState(bool state)
{
    gpio_pin_set_dt(&m_pin, state);
}

ListenerCookie
GpioZephyr::AttachIrqListener(std::function<void(bool)> on_state_change)
{
    m_on_state_change = std::move(on_state_change);

    gpio_init_callback(
        &m_callback.callback,
        [](const device*, gpio_callback* callback, uint32_t) {
            auto self = reinterpret_cast<Callback*>(callback)->self;
            self->m_on_state_change(self->GetState());
        },
        BIT(m_pin.pin));
    gpio_add_callback_dt(&m_pin, &m_callback.callback);
    gpio_pin_interrupt_configure_dt(&m_pin, GPIO_INT_EDGE_BOTH);

    return ListenerCookie([this]() {
        gpio_pin_interrupt_configure_dt(&m_pin, GPIO_INT_DISABLE);
        gpio_remove_callback_dt(&m_pin, &m_callback.callback);
        m_on_state_change = [](auto) {};
    });
}
