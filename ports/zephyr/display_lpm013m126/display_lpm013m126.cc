#include "display_lpm013m126.hh"

#include <algorithm>

namespace
{

// The mode bits (M0..M5): data update in 3-bit mode, and all clear
constexpr uint8_t kCommandUpdate = 0x80;
constexpr uint8_t kCommandAllClear = 0x20;

// The top bit of each component, as RGB from bit 2. Like the Qt simulator
constexpr uint32_t
ToRgb3(uint32_t rgb565)
{
    return ((rgb565 >> 13) & 0b100) | ((rgb565 >> 9) & 0b010) | ((rgb565 >> 4) & 0b001);
}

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

    // Black, as after the all clear below
    m_frame.fill(0);
    for (auto line = 0u; line < kHeight; ++line)
    {
        m_frame[line * kLineBytes] = kCommandUpdate;
        // 1-based, MSB first (the bits above 8 are in the command byte, and 0 here)
        m_frame[line * kLineBytes + 1] = line + 1;
    }

    // The command, then 10 dummy bits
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
    static_assert(kWidth % 8 == 0, "8 pixels are packed into 3 bytes");
    __ASSERT_NO_MSG(y + height <= kHeight);

    std::array<uint8_t, kLineBytes - kHeaderBytes> packed;

    for (auto line = y; line < y + height; ++line)
    {
        auto dst = packed.begin();

        // 8 pixels to 3 bytes, starting with the first pixel's red bit
        for (auto x = 0u; x < kWidth; x += 8)
        {
            uint32_t bits = 0;

            for (auto i = 0u; i < 8; ++i)
            {
                bits = (bits << 3) | ToRgb3(*rgb565++);
            }
            *dst++ = bits >> 16;
            *dst++ = bits >> 8;
            *dst++ = bits;
        }

        // Unchanged rows (e.g., in widened invalidated areas) aren't sent
        auto row = m_frame.begin() + line * kLineBytes + kHeaderBytes;
        if (!std::equal(packed.begin(), packed.end(), row))
        {
            std::ranges::copy(packed, row);
            m_dirty_rows.set(line);
        }
    }
}

void
DisplayLpm013m126::Flip()
{
    // A buffer (DMA chunk) per run of consecutive changed rows, all in a single transfer since
    // each row has its own address
    uint32_t count = 0;
    auto first = m_dirty_rows.find_first(true);

    while (first != m_dirty_rows.npos)
    {
        // npos if the run reaches the last row
        auto end = std::min<size_t>(m_dirty_rows.find_next(false, first), kHeight);

        m_spi_buffers[count++] = {.buf = m_frame.data() + first * kLineBytes,
                                  .len = (end - first) * kLineBytes};
        first = m_dirty_rows.find_next(true, end);
    }

    if (count == 0)
    {
        return;
    }

    m_spi_buffers[count++] = {.buf = m_trailer.data(), .len = m_trailer.size()};
    m_dirty_rows.reset();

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
DisplayLpm013m126::SetExtcominPeriod(uint32_t period)
{
    // Only the rising edges invert VCOM (the high width must be >= 2 us)
    [[maybe_unused]] auto rv = pwm_set_dt(&m_extcomin, period, period / 2);
    __ASSERT(rv == 0, "LCD EXTCOMIN failed: %d", rv);
}
