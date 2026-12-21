#pragma once

#include "hal/i_accelerometer.hh"
#include "hal/i_gpio.hh"
#include "hal/i_i2c.hh"

#include <array>
#include <atomic>
#include <optional>
#include <utility>

/**
 * @brief Kionix KX022 (or the register-compatible KX023) accelerometer on I2C
 *
 * Low-power mode, 8-bit samples at +-2g, with the FIFO in stream mode. Interrupts are routed to
 * INT1, latched and active high.
 */
class Kx022 final : public hal::IAccelerometer
{
public:
    /// The FIFO size, in 8-bit samples
    static constexpr uint8_t kFifoSamples = 84;
    /// The longest I2C read (the whole FIFO), which the bus must support
    static constexpr uint16_t kMaxReadLength = kFifoSamples * 3;
    /// With ADDR high, as on the Bangle.js 2
    static constexpr uint8_t kDefaultAddress = 0x1e;

    /**
     * @brief Construct, without touching the device until configured
     *
     * @param i2c the bus, which must support kMaxReadLength byte reads
     * @param interrupt the INT1 pin, high when active
     * @param address the 7-bit I2C address
     */
    Kx022(hal::II2c& i2c, hal::IGpio& interrupt, uint8_t address = kDefaultAddress);

    ListenerCookie AttachNotifier(IEventNotifier& notifier) final;
    void RequestSamples() final;
    Events Process() final;

private:
    enum class Step : uint8_t
    {
        kIdle,
        kIdentify,
        kConfigure,
        kRelease,
        kReadStatus,
        kReadLevel,
        kReadFifo,
    };

    // The register values of a mode
    struct Settings
    {
        uint8_t cntl1;
        uint8_t cntl2;
        uint8_t cntl3;
        uint8_t odcntl;
        uint8_t inc4;
        uint8_t tilt_timer;
        uint8_t wufc;
        uint8_t ath;
        uint8_t tilt_angle_ll;
        uint8_t buf_cntl1;
        uint8_t buf_cntl2;
    };

    // Forwards the bus and pin notifications to the attached notifier, if any
    class Forwarder : public IEventNotifier
    {
    public:
        void Notify() final;
        bool NotifyFromIsr() final;

        std::atomic<IEventNotifier*> m_notifier {nullptr};
    };

    void Configure(const Configuration& configuration) final;
    void OnTransferDone(std::span<const uint8_t> data, Events& events);
    void StartNext(Events& events);
    void StartConfiguration(Events& events);
    void StartWrite(Events& events);
    void StartRead(Step step, uint8_t reg, uint16_t length, Events& events);
    void Fail(Events& events);

    hal::II2c& m_i2c;
    hal::IGpio& m_interrupt;
    Forwarder m_forwarder;
    ListenerCookie m_interrupt_listener;

    std::optional<Settings> m_pending_settings;
    std::array<Sample, kFifoSamples> m_samples;
    // Register, value
    std::array<std::pair<uint8_t, uint8_t>, 15> m_writes;

    const uint8_t m_address;
    Step m_step {Step::kIdle};
    uint8_t m_write_index {0};
    bool m_identified {false};
    // A mode other than Off() has been applied
    bool m_active {false};
    // The applied mode uses the FIFO
    bool m_streaming {false};
    bool m_samples_requested {false};
};
