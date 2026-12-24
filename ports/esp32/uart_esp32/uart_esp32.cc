#include "uart_esp32.hh"

#include <array>
#include <atomic>
#include <driver/uart_select.h>

constexpr auto kUartBufSize = 1024;

namespace
{

// By port, since the driver callback has no user data
std::array<std::atomic<IEventNotifier*>, UART_NUM_MAX> g_rx_notifiers;

// In interrupt context
void
OnSelectEvent(uart_port_t port_number, uart_select_notif_t event, BaseType_t* task_woken)
{
    if (event != UART_SELECT_READ_NOTIF)
    {
        return;
    }

    if (auto notifier = g_rx_notifiers[port_number].load(); notifier && notifier->NotifyFromIsr())
    {
        *task_woken = pdTRUE;
    }
}

} // namespace

UartEsp32::UartEsp32(uart_port_t port_number, int baudrate, uint8_t rx_pin, uint8_t tx_pin)
    : m_port_number(port_number)
{
    uart_config_t uart_config = {
        .baud_rate = baudrate,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
        .flags =
            {
                .allow_pd = false,
                .backup_before_sleep = false,
            },
    };

    auto intr_alloc_flags = ESP_INTR_FLAG_SHARED;

    ESP_ERROR_CHECK(
        uart_driver_install(m_port_number, kUartBufSize * 2, 0, 0, NULL, intr_alloc_flags));
    ESP_ERROR_CHECK(uart_param_config(m_port_number, &uart_config));
    ESP_ERROR_CHECK(
        uart_set_pin(m_port_number, tx_pin, rx_pin, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

void
UartEsp32::Write(std::span<const uint8_t> data)
{
    uart_write_bytes(m_port_number, reinterpret_cast<const char*>(data.data()), data.size());
}

ListenerCookie
UartEsp32::AttachRxListener(IEventNotifier& notifier)
{
    g_rx_notifiers[m_port_number] = &notifier;
    uart_set_select_notif_callback(m_port_number, OnSelectEvent);

    return ListenerCookie([port_number = m_port_number]() {
        uart_set_select_notif_callback(port_number, nullptr);
        g_rx_notifiers[port_number] = nullptr;
    });
}

std::span<uint8_t>
UartEsp32::Read(std::span<uint8_t> data, milliseconds timeout)
{
    size_t in_hw_buffer = 0;
    uart_get_buffered_data_len(m_port_number, &in_hw_buffer);

    auto wanted = std::max(1u, in_hw_buffer);
    auto len = uart_read_bytes(m_port_number,
                               reinterpret_cast<char*>(data.data()),
                               std::min(wanted, data.size()),
                               pdMS_TO_TICKS(timeout.count()));
    if (len > 0)
    {
        return data.subspan(0, len);
    }
    else
    {
        return {};
    }
}
