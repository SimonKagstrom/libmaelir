#pragma once

#include "../i_pwm.hh"
#include "test.hh"

class MockPwm : public hal::IPwm
{
public:
    MAKE_MOCK1(SetDutyCycle, void(uint8_t), override);
};
