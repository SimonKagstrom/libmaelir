#include "display_lpm013m126.hh"

#include "debug_assert.hh"

namespace
{

// The mode bits (M0..M5): data update in 3-bit mode, and all clear
constexpr uint8_t kCommandUpdate = 0x80;
constexpr uint8_t kCommandAllClear = 0x20;

} // namespace

DisplayLpm013m126::DisplayLpm013m126(const spi_dt_spec& spi,
                                     const gpio_dt_spec& disp,
                                     const pwm_dt_spec& extcomin)
    : m_spi(spi)
    , m_disp(disp)
    , m_extcomin(extcomin)
{
    __ASSERT(spi_is_ready_dt(&m_spi), "LCD SPI not ready");
    __ASSERT(gpio_is_ready_dt(&m_disp), "LCD DISP not ready");
    __ASSERT(pwm_is_ready_dt(&m_extcomin), "LCD EXTCOMIN not ready");

    gpio_pin_configure_dt(&m_disp, GPIO_OUTPUT_INACTIVE);

    SetRowAddresses();

    // To black, like the frame. The command, then 10 dummy bits
    std::array<uint8_t, 2> all_clear {kCommandAllClear, 0};
    const spi_buf buffer {.buf = all_clear.data(), .len = all_clear.size()};
    const spi_buf_set buffer_set {.buffers = &buffer, .count = 1};
    [[maybe_unused]] auto rv = spi_write_dt(&m_spi, &buffer_set);
    __ASSERT(rv == 0, "LCD SPI write failed: %d", rv);

    SetExtcominPeriod(m_extcomin.period);
}

DisplayLpm013m126::~DisplayLpm013m126()
{
    pwm_set_dt(&m_extcomin, m_extcomin.period, 0);
    SetActive(false);
}

void
DisplayLpm013m126::WriteRgb565Rows(uint16_t y, uint16_t height, const uint16_t* rgb565)
{
    debug_assert(y + height <= kHeight);

    m_frame.WriteRgb565Rows(y, height, rgb565);
}

void
DisplayLpm013m126::WriteRgb111Rows(uint16_t y, uint16_t height, const uint8_t* rgb111)
{
    debug_assert(y + height <= kHeight);

    m_frame.WriteRgb111Rows(y, height, rgb111);
}

void
DisplayLpm013m126::ShiftRows(uint16_t y, uint16_t height, int16_t distance)
{
    debug_assert(y + height <= kHeight);
    debug_assert(y + distance >= 0 && y + distance + height <= kHeight);

    m_frame.ShiftRows(y, height, distance);
    SetRowAddresses();
}

void
DisplayLpm013m126::Flip()
{
    // A buffer (DMA chunk) per run of consecutive changed rows as stored, all in a single transfer
    // since each row has its own address
    uint32_t count = 0;

    m_frame.ForEachChangedRows([this, &count](auto rows) {
        // Only read, but spi_buf is also used for reception
        m_spi_buffers[count++] = {.buf = const_cast<uint8_t*>(rows.data()), .len = rows.size()};
    });

    if (count == 0)
    {
        return;
    }

    m_spi_buffers[count++] = {.buf = m_trailer.data(), .len = m_trailer.size()};
    m_frame.ClearChangedRows();

    const spi_buf_set buffer_set {.buffers = m_spi_buffers.data(), .count = count};
    [[maybe_unused]] auto rv = spi_write_dt(&m_spi, &buffer_set);
    __ASSERT(rv == 0, "LCD SPI write failed: %d", rv);
}

void
DisplayLpm013m126::Suspend()
{
    SetExtcominPeriod(kSuspendedPeriod);
}

void
DisplayLpm013m126::Resume()
{
    SetExtcominPeriod(m_extcomin.period);
}

void
DisplayLpm013m126::SetActive(bool active)
{
    gpio_pin_set_dt(&m_disp, active);
}

void
DisplayLpm013m126::SetRowAddresses()
{
    m_frame.SetHeaders([](auto y) {
        // 1-based, MSB first (the bits above 8 are in the command byte, and 0 here)
        return Frame::Header {kCommandUpdate, static_cast<uint8_t>(y + 1)};
    });
}

void
DisplayLpm013m126::SetExtcominPeriod(uint32_t period)
{
    // Only the rising edges invert VCOM (the high width must be >= 2 us)
    [[maybe_unused]] auto rv = pwm_set_dt(&m_extcomin, period, period / 2);
    __ASSERT(rv == 0, "LCD EXTCOMIN failed: %d", rv);
}
