#pragma once

#include "hal/i_power_control.hh"
#include "hal/i_row_display.hh"
#include "rgb111_frame.hh"

#include <array>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/drivers/spi.h>

/**
 * The JDI LPM013M126 176x176 8-colour memory LCD (Bangle.js 2), written in 3-bit mode.
 *
 * Instead of Zephyr's jdi,lpm013m126 driver, which bit-reverses the line address and sends no
 * trailing dummy bytes. Espruino's driver (lcd_memlcd.c) is the reference for the protocol.
 *
 * Written rows are kept in a packed frame (~12 KB), and those which were written or shifted are
 * sent on Flip(). Shifted rows are not copied, only sent with their new addresses.
 *
 * Suspend() keeps the image, but lowers EXTCOMIN to the spec minimum (1 Hz) for a static display
 * with the backlight off. Resume() restores the devicetree rate.
 */
class DisplayLpm013m126 : public hal::WithPowerControl<hal::IRowDisplay>
{
public:
    /**
     * @brief Construct, clear the display and start EXTCOMIN. The display starts blank, see
     * Enable()
     *
     * @param spi the display on the SPI bus, mode 0, MSB first
     * @param disp the DISP pin, which shows the memory contents when active
     * @param extcomin the EXTCOMIN pin, which inverts the VCOM polarity. Driven at the period of
     * the spec, with a 50% duty cycle
     */
    DisplayLpm013m126(const spi_dt_spec& spi, const gpio_dt_spec& disp, const pwm_dt_spec& extcomin);

    ~DisplayLpm013m126() override;

    DisplayLpm013m126(const DisplayLpm013m126&) = delete;
    DisplayLpm013m126& operator=(const DisplayLpm013m126&) = delete;

    void WriteRgb565Rows(uint16_t y, uint16_t height, const uint16_t* rgb565) final;
    void WriteRgb111Rows(uint16_t y, uint16_t height, const uint8_t* rgb111) final;
    void ShiftRows(uint16_t y, uint16_t height, int16_t distance) final;

    /// @brief Send the rows written or shifted since the last Flip()
    void Flip() final;

    void Suspend() final;
    void Resume() final;

private:
    static constexpr auto kWidth = 176;
    static constexpr auto kHeight = 176;
    // The command and the 1-based line address
    static constexpr auto kHeaderBytes = 2;
    // Dummy bytes at the end of each transfer
    static constexpr auto kTrailerBytes = 2;
    // Every other row changed, plus the trailer
    static constexpr auto kMaxSpiBuffers = (kHeight + 1) / 2 + 1;
    // fEXTCOMIN min, and the spec's power consumption condition (COM 0.5 Hz)
    static constexpr uint32_t kSuspendedPeriod = PWM_HZ(1);

    using Frame = Rgb111Frame<kWidth, kHeight, kHeaderBytes>;

    void SetActive(bool active) final;
    // In the row headers, after a shift
    void SetRowAddresses();
    void SetExtcominPeriod(uint32_t period);

    const spi_dt_spec m_spi;
    const gpio_dt_spec m_disp;
    const pwm_dt_spec m_extcomin;

    // As sent to the display, header included. In RAM for the DMA, like the trailer
    Frame m_frame;
    std::array<uint8_t, kTrailerBytes> m_trailer {};
    // A member, since it's ~700 bytes in the worst case
    std::array<spi_buf, kMaxSpiBuffers> m_spi_buffers;
};
