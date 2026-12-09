#pragma once

#include "../i_i2c.hh"
#include "test.hh"

class MockI2c : public hal::II2c
{
public:
    // The comma would split the macro argument
    using Result = std::expected<std::span<const uint8_t>, Error>;

    MAKE_MOCK4(StartWriteRead,
               bool(uint8_t, std::span<const uint8_t>, uint16_t, IEventNotifier&),
               override);
    MAKE_MOCK0(ReceiveData, Result(), override);
};
