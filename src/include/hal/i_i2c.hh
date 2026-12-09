#pragma once

#include "event_notifier.hh"

#include <cstdint>
#include <expected>
#include <span>

namespace hal
{

/**
 * @brief An I2C bus, used asynchronously: start a transfer, wait for the notification, then
 * receive the result. One transfer at a time, with the buffers owned by the driver
 */
class II2c
{
public:
    enum class Error : uint8_t
    {
        /// No transfer started, or its result already received
        kIdle,
        /// The transfer hasn't completed yet
        kInProgress,
        /// No ACK (e.g., an absent or powered-off device), or another bus error
        kTransferFailed,
    };

    virtual ~II2c() = default;

    /**
     * @brief Start a write followed by a read, with a repeated start in between
     *
     * Either part may be empty, but not both. @a write is copied, so it needn't outlive the call.
     * A result not yet received is dropped.
     *
     * @param address the 7-bit device address
     * @param write the data to write, typically a register address (and values)
     * @param read_length the number of bytes to read after the write
     * @param notifier notified on completion, possibly from an interrupt
     *
     * @return false if a transfer is in progress, the lengths are invalid or exceed the
     * driver's storage, or the transfer couldn't be queued
     */
    virtual bool StartWriteRead(uint8_t address,
                                std::span<const uint8_t> write,
                                uint16_t read_length,
                                IEventNotifier& notifier) = 0;

    /**
     * @brief Receive the result of the last transfer. Returned once, kIdle after that
     *
     * @return the data read (empty for a write-only transfer), valid until the next
     * StartWriteRead(), or the error
     */
    virtual std::expected<std::span<const uint8_t>, Error> ReceiveData() = 0;
};

} // namespace hal
