#pragma once

#include "hal/i_gpio.hh"

#include <zephyr/drivers/gpio.h>

class GpioZephyr : public hal::IGpio
{
public:
    enum class Direction
    {
        kInput,
        kOutput,

        kValueCount,
    };

    /**
     * @brief Construct from a devicetree pin, e.g. GPIO_DT_SPEC_GET(node, gpios)
     *
     * @param pin the pin. The polarity and pull come from its devicetree flags
     * @param direction input or output. Outputs start inactive
     */
    GpioZephyr(const gpio_dt_spec& pin, Direction direction);

    bool GetState() const final;

    void SetState(bool state) final;

    /// @brief Listen to both edges. The listener is called in interrupt context
    ListenerCookie AttachIrqListener(std::function<void(bool)> on_state_change) final;

private:
    // gpio_callback first, to get back to the object from the driver's callback pointer
    struct Callback
    {
        gpio_callback callback;
        GpioZephyr* self;
    };


    const gpio_dt_spec m_pin;
    Callback m_callback {{}, this};
    std::function<void(bool)> m_on_state_change {[](auto) {}};
};
