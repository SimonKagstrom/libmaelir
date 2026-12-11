#pragma once

#include "hal/i_touch.hh"
#include "mock_power_control.hh"

#include <trompeloeil.hpp>

/// Adds ITouch mocks on top of Base, which must derive from hal::ITouch
template <typename Base>
class MockTouchMixin : public Base
{
public:
    MAKE_MOCK1(AttachIrqListener, ListenerCookie(std::function<void()>), override);
    MAKE_MOCK0(GetActiveTouchData, std::span<const hal::ITouch::Data>(), override);
};

using MockTouch = MockTouchMixin<hal::ITouch>;
using MockPowerTouch = MockPowerControlMixin<MockTouchMixin<hal::WithPowerControl<hal::ITouch>>>;
