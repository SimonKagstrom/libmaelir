#include "uart_zephyr.hh"

#include <chrono>
#include <zephyr/drivers/uart.h>

namespace
{

// Inactivity after which received data is passed on, before the DMA buffer is full
constexpr auto kRxIdleTimeout = 5ms;
// Normally within a few characters
constexpr auto kRxStopTimeout = 100ms;

} // namespace

UartZephyr::UartZephyr(const device* uart, size_t dma_buffer_size)
    : m_uart(uart)
    , m_dma_buffers {std::vector<uint8_t>(dma_buffer_size), std::vector<uint8_t>(dma_buffer_size)}
{
    uart_callback_set(
        m_uart,
        [](const device*, uart_event* event, void* user_data) {
            static_cast<UartZephyr*>(user_data)->OnEvent(*event);
        },
        static_cast<void*>(this));
}

void
UartZephyr::Suspend()
{
    if (!m_resumed.exchange(false))
    {
        return;
    }

    // Fails if the reception just stopped by itself, e.g., on an error
    if (uart_rx_disable(m_uart) == 0)
    {
        m_rx_stopped.try_acquire_for(kRxStopTimeout);
    }
}

void
UartZephyr::Resume()
{
    if (m_resumed)
    {
        return;
    }

    // The reception is stopped, so nothing else uses these
    m_rx_stopped.try_acquire();
    m_rx_queue.clear();

    m_resumed = true;
    StartReceive();
}

ListenerCookie
UartZephyr::AttachRxListener(IEventNotifier& notifier)
{
    m_rx_notifier = &notifier;

    return ListenerCookie([this]() { m_rx_notifier = nullptr; });
}

void
UartZephyr::Write(std::span<const uint8_t> data)
{
    if (uart_tx(m_uart, data.data(), data.size(), SYS_FOREVER_US) == 0)
    {
        m_tx_done.acquire();
    }
}

std::span<uint8_t>
UartZephyr::Read(std::span<uint8_t> data, milliseconds timeout)
{
    if (m_rx_queue.empty())
    {
        // Clear a release for data that has already been read, then check again so that data
        // arriving in between isn't missed
        m_rx_available.try_acquire();
        if (m_rx_queue.empty())
        {
            m_rx_available.try_acquire_for(timeout);
        }
    }

    size_t count = 0;
    while (count < data.size() && m_rx_queue.pop(data[count]))
    {
        count++;
    }

    return data.subspan(0, count);
}

void
UartZephyr::StartReceive()
{
    m_current_dma_buffer = 0;
    auto& buffer = m_dma_buffers[m_current_dma_buffer];
    uart_rx_enable(m_uart,
                   buffer.data(),
                   buffer.size(),
                   std::chrono::microseconds(kRxIdleTimeout).count());
}

void
UartZephyr::OnEvent(const uart_event& event)
{
    switch (event.type)
    {
    case UART_TX_DONE:
    case UART_TX_ABORTED:
        m_tx_done.release_from_isr();
        break;

    case UART_RX_RDY:
        for (auto c : std::span(event.data.rx.buf + event.data.rx.offset, event.data.rx.len))
        {
            if (!m_rx_queue.push(c))
            {
                break;
            }
        }
        m_rx_available.release_from_isr();
        if (auto notifier = m_rx_notifier.load())
        {
            notifier->NotifyFromIsr();
        }
        break;

    case UART_RX_BUF_REQUEST: {
        // The other buffer is done by now
        m_current_dma_buffer ^= 1;
        auto& buffer = m_dma_buffers[m_current_dma_buffer];
        uart_rx_buf_rsp(m_uart, buffer.data(), buffer.size());
        break;
    }

    case UART_RX_DISABLED:
        if (m_resumed)
        {
            // E.g., after a framing error
            StartReceive();
        }
        else
        {
            m_rx_stopped.release_from_isr();
        }
        break;

    default:
        break;
    }
}
