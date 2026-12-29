#pragma once

#include "hal/i_watchdog.hh"
#include "test.hh"

class MockWatchdog : public hal::IWatchdog
{
public:
    MAKE_MOCK0(Pet, void(), override);
};
