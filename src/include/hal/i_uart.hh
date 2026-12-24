#pragma once
#include "event_notifier.hh"
#include "listener_cookie.hh"
#include "time.hh"

#include <cstdint>
#include <span>

namespace hal
{

class IUart
{
public:
    virtual ~IUart() = default;

    /// Blocking send of data
    virtual void Write(std::span<const uint8_t> data) = 0;

    /**
     * @brief Blocking read of data
     *
     * @param data the buffer to read into
     * @param timeout the timeout for the read operation, or 0 to only read what's already
     * received, without blocking
     *
     * @return a span to the read data, which refers to the input parameter
     */
    virtual std::span<uint8_t> Read(std::span<uint8_t> data, milliseconds timeout) = 0;

    /**
     * @brief Notify when data has been received, for asynchronous use
     *
     * Read with a zero timeout until there's nothing left on the notification, since there isn't
     * one per read. Only one listener at a time.
     *
     * @param notifier notified on new data, possibly from an interrupt
     *
     * @return a cookie, which stops the notifications when released
     */
    [[nodiscard]] virtual ListenerCookie AttachRxListener(IEventNotifier& notifier) = 0;
};

} // namespace hal
