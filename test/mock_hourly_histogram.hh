#pragma once

#include "i_hourly_histogram.hh"
#include "test.hh"

class MockHourlyHistogram : public IHourlyHistogram
{
public:
    MAKE_MOCK1(Enable, void(uint32_t), override);
    MAKE_MOCK1(Add, void(uint32_t), override);
    MAKE_CONST_MOCK0(Read, Day(), override);
};
