#pragma once

#include "hal/i_power_control.hh"
#include "hal/i_uart.hh"
#include "semaphore.hh"

#include <array>
#include <atomic>
#include <etl/queue_spsc_atomic.h>
#include <vector>

struct device;
struct uart_event;

/**
 * @brief A UART on the Zephyr async API (CONFIG_UART_ASYNC_API). Receives continuously while
 * resumed
 *
 * Starts suspended. With CONFIG_PM_DEVICE_RUNTIME, and zephyr,pm-device-runtime-auto for the UART,
 * the driver powers down the UART while it's suspended.
 */
class UartZephyr : public hal::WithPowerControl<hal::IUart>
{
public:
    /**
     * @brief Construct from a devicetree UART, e.g. DEVICE_DT_GET(DT_CHOSEN(...))
     *
     * @param uart the UART device. The baud rate etc. come from the devicetree
     * @param dma_buffer_size the size of each of the two receive buffers. The reader is woken when
     * one is full, or on a pause in the data
     */
    UartZephyr(const device* uart, size_t dma_buffer_size);

private:
    static constexpr auto kRxQueueSize = 1024;

    void Write(std::span<const uint8_t> data) final;
    std::span<uint8_t> Read(std::span<uint8_t> data, milliseconds timeout) final;
    ListenerCookie AttachRxListener(IEventNotifier& notifier) final;

    // Waits for the reception to stop
    void Suspend() final;
    // Drops what was received before
    void Resume() final;

    void StartReceive();

    // In interrupt context
    void OnEvent(const uart_event& event);

    const device* m_uart;

    std::array<std::vector<uint8_t>, 2> m_dma_buffers;
    uint8_t m_current_dma_buffer {0};

    // Written from the interrupt, read by Read(). Data is dropped when full
    etl::queue_spsc_atomic<uint8_t, kRxQueueSize> m_rx_queue;
    os::binary_semaphore m_rx_available {0};
    os::binary_semaphore m_tx_done {0};
    os::binary_semaphore m_rx_stopped {0};

    std::atomic<IEventNotifier*> m_rx_notifier {nullptr};
    // Cleared to stop the reception, which is otherwise restarted on errors
    std::atomic<bool> m_resumed {false};
};
