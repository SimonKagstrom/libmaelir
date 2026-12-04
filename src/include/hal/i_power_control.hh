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
class WithPowerControl
    : public T
    , public IPowerControl
{
};

} // namespace hal
