#include "kx022.hh"

#include <algorithm>

namespace
{

// Registers. Those marked * in the datasheet may only be changed in standby (CNTL1.PC1 = 0)
constexpr uint8_t kWhoAmI = 0x0f;
constexpr uint8_t kIns2 = 0x13;
constexpr uint8_t kCntl1 = 0x18;
constexpr uint8_t kCntl3 = 0x1a;
constexpr uint8_t kOdcntl = 0x1b;
constexpr uint8_t kInc1 = 0x1c;
constexpr uint8_t kInc2 = 0x1d;
constexpr uint8_t kInc4 = 0x1f;
constexpr uint8_t kIntRel = 0x17;
constexpr uint8_t kWufc = 0x23;
constexpr uint8_t kAth = 0x30;
constexpr uint8_t kBufCntl1 = 0x3a;
constexpr uint8_t kBufCntl2 = 0x3b;
constexpr uint8_t kBufStatus1 = 0x3c;
constexpr uint8_t kBufClear = 0x3e;
constexpr uint8_t kBufRead = 0x3f;

constexpr uint8_t kWhoAmIKx022 = 0x14;
constexpr uint8_t kWhoAmIKx023 = 0x15;

// CNTL1. RES = 0 (low power) and GSEL = 0 (+-2g)
constexpr uint8_t kCntl1Pc1 = 1 << 7;
constexpr uint8_t kCntl1Wufe = 1 << 1;

// CNTL3: the tilt and tap rates at their reset values, OWUF in the low bits
constexpr uint8_t kCntl3TiltTapDefault = 0x98;

// INC1: INT1 enabled, active high, latched until INT_REL is read
constexpr uint8_t kInc1Ien1 = 1 << 5;
constexpr uint8_t kInc1Iea1 = 1 << 4;
// INC2: motion in either direction on all axes
constexpr uint8_t kInc2AllAxes = 0x3f;
// INC4 (routing to INT1) and INS2 (the source) share the bit positions
constexpr uint8_t kBfi = 1 << 6;
constexpr uint8_t kWmi = 1 << 5;
constexpr uint8_t kWuf = 1 << 1;

// BUF_CNTL2: enabled, 8-bit samples, stream mode (the oldest sample dropped when full)
constexpr uint8_t kBufCntl2Bufe = 1 << 7;
constexpr uint8_t kBufCntl2Stream = 0x01;

// IAccelerometer::Rate is the OWUF encoding (CNTL3), and these are its rates
using Rate = hal::IAccelerometer::Rate;
constexpr std::array kRatesHz = {0.781f, 1.563f, 3.125f, 6.25f, 12.5f, 25.0f, 50.0f, 100.0f};
static_assert(static_cast<uint8_t>(Rate::k0_781Hz) == 0 &&
              static_cast<uint8_t>(Rate::k100Hz) == kRatesHz.size() - 1);
// ATH counts per g, independent of GSEL
constexpr uint32_t kAthCountsPerG = 16;

// ODCNTL.OSA, where the rates below 12.5 Hz come after 1600 Hz
uint8_t
OsaFromOwuf(uint8_t owuf)
{
    return owuf < 4 ? 0x08 + owuf : owuf - 4;
}

int16_t
ToMilliG(uint8_t raw)
{
    // 64 counts per g at +-2g
    return static_cast<int8_t>(raw) * 1000 / 64;
}

} // namespace

void
Kx022::Forwarder::Notify()
{
    if (auto notifier = m_notifier.load(); notifier)
    {
        notifier->Notify();
    }
}

bool
Kx022::Forwarder::NotifyFromIsr()
{
    if (auto notifier = m_notifier.load(); notifier)
    {
        return notifier->NotifyFromIsr();
    }

    return false;
}

Kx022::Kx022(hal::II2c& i2c, hal::IGpio& interrupt, uint8_t address)
    : m_i2c(i2c)
    , m_interrupt(interrupt)
    , m_address(address)
{
    // Context: Interrupt
    m_interrupt_listener = m_interrupt.AttachIrqListener([this](bool active) {
        if (active)
        {
            m_forwarder.NotifyFromIsr();
        }
    });
}

ListenerCookie
Kx022::AttachNotifier(IEventNotifier& notifier)
{
    m_forwarder.m_notifier = &notifier;

    return ListenerCookie([this]() { m_forwarder.m_notifier = nullptr; });
}

void
Kx022::Configure(const Configuration& configuration)
{
    // Rate matches OWUF
    auto owuf = static_cast<uint8_t>(configuration.rate);
    auto motion = configuration.mode != Mode::kOff && configuration.motion_threshold_mg > 0;
    auto streaming = configuration.mode == Mode::kStreaming;

    Settings settings {
        .cntl1 = configuration.mode == Mode::kOff
                     ? uint8_t {0}
                     : static_cast<uint8_t>(kCntl1Pc1 | (motion ? kCntl1Wufe : 0)),
        .cntl3 = static_cast<uint8_t>(kCntl3TiltTapDefault | owuf),
        .odcntl = OsaFromOwuf(owuf),
        .inc4 = static_cast<uint8_t>((streaming ? kWmi : 0) | (motion ? kWuf : 0)),
    };

    if (motion)
    {
        settings.ath = std::clamp<uint32_t>(
            (configuration.motion_threshold_mg * kAthCountsPerG + 500) / 1000, 1, 255);
        settings.wufc = std::clamp<uint32_t>(
            static_cast<uint32_t>(configuration.motion_duration.count() * kRatesHz[owuf] / 1000 +
                                  0.5f),
            0,
            255);
    }
    if (streaming)
    {
        settings.buf_cntl1 = std::clamp<uint8_t>(configuration.watermark, 1, kFifoSamples);
        settings.buf_cntl2 = kBufCntl2Bufe | kBufCntl2Stream;
    }

    m_pending_settings = settings;
    m_forwarder.Notify();
}

void
Kx022::RequestSamples()
{
    m_samples_requested = true;
    m_forwarder.Notify();
}

hal::IAccelerometer::Events
Kx022::Process()
{
    Events events;

    if (m_step != Step::kIdle)
    {
        auto result = m_i2c.ReceiveData();

        if (!result && result.error() == hal::II2c::Error::kInProgress)
        {
            return events;
        }

        if (result)
        {
            OnTransferDone(*result, events);
        }
        else
        {
            Fail(events);
        }
    }

    if (m_step == Step::kIdle)
    {
        StartNext(events);
    }

    return events;
}

void
Kx022::OnTransferDone(std::span<const uint8_t> data, Events& events)
{
    auto step = std::exchange(m_step, Step::kIdle);

    switch (step)
    {
    case Step::kIdle:
        break;

    case Step::kIdentify:
        if (data.size() == 1 && (data[0] == kWhoAmIKx022 || data[0] == kWhoAmIKx023))
        {
            m_identified = true;
            StartConfiguration(events);
        }
        else
        {
            Fail(events);
        }
        break;

    case Step::kConfigure:
        m_write_index++;
        if (m_write_index < m_writes.size())
        {
            StartWrite(events);
        }
        else
        {
            // Drop an interrupt latched under an earlier configuration
            StartRead(Step::kRelease, kIntRel, 1, events);
        }
        break;

    case Step::kRelease:
        break;

    case Step::kReadStatus:
        // INS2, INS3, STATUS_REG, reserved and INT_REL, where the INT_REL read releases the latched
        // interrupts. In one transfer, so that none is released before it's seen
        if (data.size() == 5)
        {
            events.motion = (data[0] & kWuf) != 0;
            if (data[0] & (kWmi | kBfi))
            {
                m_samples_requested = true;
            }
        }
        if (m_samples_requested)
        {
            StartRead(Step::kReadLevel, kBufStatus1, 1, events);
        }
        break;

    case Step::kReadLevel:
        // In bytes, 3 per sample
        if (auto samples = std::min<uint8_t>(data.empty() ? 0 : data[0] / 3, kFifoSamples);
            samples > 0)
        {
            // Burst reads from BUF_READ advance through the FIFO, not the registers
            StartRead(Step::kReadFifo, kBufRead, samples * 3, events);
        }
        else
        {
            m_samples_requested = false;
        }
        break;

    case Step::kReadFifo: {
        auto count = std::min<size_t>(data.size() / 3, m_samples.size());

        for (auto i = 0u; i < count; i++)
        {
            m_samples[i] = {
                ToMilliG(data[i * 3]), ToMilliG(data[i * 3 + 1]), ToMilliG(data[i * 3 + 2])};
        }
        events.samples = std::span<const Sample>(m_samples.data(), count);
        m_samples_requested = false;
        break;
    }
    }
}

void
Kx022::StartNext(Events& events)
{
    if (m_pending_settings)
    {
        if (m_identified)
        {
            StartConfiguration(events);
        }
        else
        {
            StartRead(Step::kIdentify, kWhoAmI, 1, events);
        }
    }
    else if (m_active && m_interrupt.GetState())
    {
        // INS2 through INT_REL
        StartRead(Step::kReadStatus, kIns2, 5, events);
    }
    else if (m_active && m_samples_requested)
    {
        StartRead(Step::kReadLevel, kBufStatus1, 1, events);
    }
}

void
Kx022::StartConfiguration(Events& events)
{
    auto settings = *std::exchange(m_pending_settings, std::nullopt);

    m_writes = {{
        // Standby, to allow the changes
        {kCntl1, 0},
        {kCntl3, settings.cntl3},
        {kOdcntl, settings.odcntl},
        {kInc1, kInc1Ien1 | kInc1Iea1},
        {kInc2, kInc2AllAxes},
        {kInc4, settings.inc4},
        {kWufc, settings.wufc},
        {kAth, settings.ath},
        {kBufCntl1, settings.buf_cntl1},
        {kBufCntl2, settings.buf_cntl2},
        // Any value clears it
        {kBufClear, 0},
        {kCntl1, settings.cntl1},
    }};
    m_write_index = 0;
    m_active = (settings.cntl1 & kCntl1Pc1) != 0;
    m_samples_requested = false;

    StartWrite(events);
}

void
Kx022::StartWrite(Events& events)
{
    auto [reg, value] = m_writes[m_write_index];
    const std::array<uint8_t, 2> write = {reg, value};

    if (m_i2c.StartWriteRead(m_address, write, 0, m_forwarder))
    {
        m_step = Step::kConfigure;
    }
    else
    {
        Fail(events);
    }
}

void
Kx022::StartRead(Step step, uint8_t reg, uint16_t length, Events& events)
{
    const std::array<uint8_t, 1> write = {reg};

    if (m_i2c.StartWriteRead(m_address, write, length, m_forwarder))
    {
        m_step = step;
    }
    else
    {
        Fail(events);
    }
}

void
Kx022::Fail(Events& events)
{
    events.failed = true;
    m_step = Step::kIdle;
    m_identified = false;
    m_active = false;
    m_samples_requested = false;
    m_pending_settings = std::nullopt;
}
