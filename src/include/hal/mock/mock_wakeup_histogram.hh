#pragma once

#include "../i_wakeup_histogram.hh"
#include "test.hh"

class MockWakeupHistogram : public hal::IWakeupHistogram
{
public:
    MAKE_MOCK1(Enable, void(uint32_t), override);
    MAKE_CONST_MOCK0(Read, Day(), override);
};
