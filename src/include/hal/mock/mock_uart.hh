#pragma once

#include "hal/i_uart.hh"

#include <trompeloeil.hpp>

/// Adds IUart mocks on top of Base, which must derive from hal::IUart
template <typename Base>
class MockUartMixin : public Base
{
public:
    MAKE_MOCK1(Write, void(std::span<const uint8_t>), override);
    MAKE_MOCK2(Read, std::span<uint8_t>(std::span<uint8_t>, milliseconds), override);
    MAKE_MOCK1(AttachRxListener, ListenerCookie(IEventNotifier&), override);
};

using MockUart = MockUartMixin<hal::IUart>;
