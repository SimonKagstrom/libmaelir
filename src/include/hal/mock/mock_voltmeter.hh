#pragma once

#include "../i_voltmeter.hh"
#include "test.hh"

class MockVoltmeter : public hal::IVoltmeter
{
public:
    MAKE_MOCK0(ReadMillivolts, std::optional<uint32_t>(), override);
};
