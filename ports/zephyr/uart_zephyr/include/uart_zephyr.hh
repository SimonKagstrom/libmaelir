#pragma once

#include "hal/i_uart.hh"
#include "semaphore.hh"

#include <array>
#include <etl/queue_spsc_atomic.h>

struct device;
struct uart_event;

/**
 * @brief A UART on the Zephyr async API (CONFIG_UART_ASYNC_API). Receives continuously
 */
class UartZephyr : public hal::IUart
{
public:
    /**
     * @brief Construct from a devicetree UART, e.g. DEVICE_DT_GET(DT_CHOSEN(...))
     *
     * @param uart the UART device. The baud rate etc. come from the devicetree
     */
    explicit UartZephyr(const device* uart);

private:
    static constexpr auto kDmaBufferSize = 64;
    static constexpr auto kRxQueueSize = 512;

    void Write(std::span<const uint8_t> data) final;
    std::span<uint8_t> Read(std::span<uint8_t> data, milliseconds timeout) final;

    void StartReceive();

    // In interrupt context
    void OnEvent(const uart_event& event);

    const device* m_uart;

    std::array<std::array<uint8_t, kDmaBufferSize>, 2> m_dma_buffers;
    uint8_t m_current_dma_buffer {0};

    // Written from the interrupt, read by Read(). Data is dropped when full
    etl::queue_spsc_atomic<uint8_t, kRxQueueSize> m_rx_queue;
    os::binary_semaphore m_rx_available {0};
    os::binary_semaphore m_tx_done {0};
};
