#pragma once

#include "hal/i_power_control.hh"

#include <trompeloeil.hpp>

/**
 * @brief Adds Suspend()/Resume() mocks on top of Base.
 *
 * Combine with other mock mixins for WithPowerControl objects:
 * @code
 * using MockPowerUart = MockPowerControlMixin<MockUartMixin<hal::WithPowerControl<hal::IUart>>>;
 * @endcode
 */
template <typename Base>
class MockPowerControlMixin : public Base
{
public:
    MAKE_MOCK0(Suspend, void(), override);
    MAKE_MOCK0(Resume, void(), override);
};

using MockPowerControl = MockPowerControlMixin<hal::IPowerControl>;
