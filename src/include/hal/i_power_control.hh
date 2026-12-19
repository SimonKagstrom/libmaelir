#pragma once

#include <type_traits>

namespace hal
{

class IPowerControl
{
public:
    virtual ~IPowerControl() = default;

    virtual void Suspend() = 0;
    virtual void Resume() = 0;

    /**
     * @brief Hint that the device may save power while resumed, with reduced performance
     *
     * Best effort, and ignored by devices without such a mode. Can be repeated.
     *
     * @param enabled true to allow the low-power mode, false for full performance
     */
    virtual void SetLowPowerMode([[maybe_unused]] bool enabled)
    {
        // NOP
    }
};

/**
 * @brief Combines a HAL interface with IPowerControl.
 *
 * Usage:
 * @code
 * class NrfUart : public hal::WithPowerControl<hal::IUart> { ... };
 * Driver(hal::WithPowerControl<hal::IUart>& uart);
 * @endcode
 */
template <typename T>
    requires(std::is_abstract_v<T> && !std::is_base_of_v<IPowerControl, T>)
class WithPowerControl : public T, public IPowerControl
{
};

} // namespace hal
