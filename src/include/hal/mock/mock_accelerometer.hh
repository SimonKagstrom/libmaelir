#pragma once

#include "../i_accelerometer.hh"
#include "test.hh"

class MockAccelerometer : public hal::IAccelerometer
{
public:
    // Public here, to check the configuration of the mode methods
    using hal::IAccelerometer::Configuration;
    using hal::IAccelerometer::Mode;

    MAKE_MOCK1(AttachNotifier, ListenerCookie(IEventNotifier&), override);
    MAKE_MOCK1(Configure, void(const Configuration&), override);
    MAKE_MOCK0(RequestSamples, void(), override);
    MAKE_MOCK0(Process, Events(), override);
};
