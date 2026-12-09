#pragma once

#include "hal/i_i2c.hh"

#include <array>
#include <atomic>
#include <zephyr/drivers/i2c.h>
#include <zephyr/rtio/rtio.h>

/**
 * @brief An I2C bus on Zephyr's RTIO API (CONFIG_I2C_RTIO)
 *
 * Asynchronous on drivers with native RTIO support (nRF TWIM). Others, e.g. gpio-i2c, run the
 * transfer in an RTIO work-queue thread, from where the completion is notified. With runtime PM,
 * the bus is only resumed during a transfer.
 *
 * Use from one thread. Separate instances may share a bus. Use I2cZephyr for the storage.
 */
class I2cZephyrBase : public hal::II2c
{
public:
    /// Transfers in progress at the same time, over all instances
    static constexpr auto kMaxTransfers = 5;

protected:
    I2cZephyrBase(const device* bus,
                  std::span<uint8_t> write_buffer,
                  std::span<uint8_t> read_buffer);

private:
    enum class State : uint8_t
    {
        kIdle,
        kInProgress,
        kDone,
        kFailed,
    };

    bool StartWriteRead(uint8_t address,
                        std::span<const uint8_t> write,
                        uint16_t read_length,
                        IEventNotifier& notifier) final;
    std::expected<std::span<const uint8_t>, Error> ReceiveData() final;

    // In interrupt or RTIO work-queue context
    static void OnDone(rtio* r, const rtio_sqe* sqe, int result, void* arg);

    const std::span<uint8_t> m_write_buffer;
    const std::span<uint8_t> m_read_buffer;
    IEventNotifier* m_notifier {nullptr};
    rtio_iodev m_iodev;
    // The address is set per transfer
    i2c_dt_spec m_spec;
    uint16_t m_read_length {0};
    std::atomic<State> m_state {State::kIdle};
};

/**
 * @brief An I2C bus with storage for the transfers
 *
 * @tparam kMaxReadLength the longest read
 * @tparam kMaxWriteLength the longest write (register address and values)
 */
template <size_t kMaxReadLength, size_t kMaxWriteLength = 8>
class I2cZephyr final : public I2cZephyrBase
{
public:
    /**
     * @brief Construct from a devicetree I2C bus, e.g. DEVICE_DT_GET(DT_NODELABEL(i2c1))
     *
     * @param bus the I2C bus. The bit rate comes from the devicetree
     */
    explicit I2cZephyr(const device* bus)
        // The arrays are trivially initialized, so passing them before construction is fine
        : I2cZephyrBase(bus, m_write_storage, m_read_storage)
    {
    }

private:
    // Accessed by DMA, so in RAM (not flash) for the writes too
    std::array<uint8_t, kMaxWriteLength> m_write_storage;
    std::array<uint8_t, kMaxReadLength> m_read_storage;
};
