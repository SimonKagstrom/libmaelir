#include "kx022.hh"
#include "test.hh"

#include <deque>
#include <vector>

namespace
{

constexpr uint8_t kTscp = 0x10;
constexpr uint8_t kCntl1 = 0x18;
constexpr uint8_t kCntl2 = 0x19;
constexpr uint8_t kCntl3 = 0x1a;
constexpr uint8_t kOdcntl = 0x1b;
constexpr uint8_t kInc1 = 0x1c;
constexpr uint8_t kInc4 = 0x1f;
constexpr uint8_t kTiltTimer = 0x22;
constexpr uint8_t kWufc = 0x23;
constexpr uint8_t kAth = 0x30;
constexpr uint8_t kTiltAngleLl = 0x32;
constexpr uint8_t kBufCntl1 = 0x3a;
constexpr uint8_t kBufCntl2 = 0x3b;

class CountingNotifier : public IEventNotifier
{
public:
    void Notify() final
    {
        count++;
    }

    bool NotifyFromIsr() final
    {
        count++;
        return false;
    }

    unsigned count {0};
};

class FakeGpio : public hal::IGpio
{
public:
    bool GetState() const final
    {
        return state;
    }

    void SetState(bool new_state) final
    {
        auto rising = new_state && !state;

        state = new_state;
        if (rising)
        {
            on_change(true);
        }
    }

    ListenerCookie AttachIrqListener(std::function<void(bool)> on_state_change) final
    {
        on_change = std::move(on_state_change);
        return ListenerCookie([this]() { on_change = [](bool) {}; });
    }

    std::function<void(bool)> on_change {[](bool) {}};
    bool state {false};
};

// The KX022 registers, FIFO and latched INT1, behind an I2C bus
class FakeKx022 : public hal::II2c
{
public:
    explicit FakeKx022(FakeGpio& int1)
        : m_int1(int1)
    {
        registers[0x0f] = 0x14;
        registers[kTscp] = 0x20;
        registers[kCntl3] = 0x98;
        registers[kInc1] = 0x10;
        registers[kAth] = 0x08;
    }

    bool StartWriteRead(uint8_t address,
                        std::span<const uint8_t> write,
                        uint16_t read_length,
                        IEventNotifier& notifier) final
    {
        if (m_state == State::kInProgress || m_state == State::kDone)
        {
            return false;
        }
        REQUIRE(address == 0x1e);
        REQUIRE(!write.empty());

        m_notifier = &notifier;
        m_data.clear();
        m_failed = fail_transfers;

        if (!m_failed)
        {
            if (write.size() == 2)
            {
                Write(write[0], write[1]);
            }
            for (auto i = 0; i < read_length; i++)
            {
                m_data.push_back(Read(write[0] == 0x3f ? 0x3f : write[0] + i));
            }
        }

        m_state = State::kInProgress;
        if (!hold_transfers)
        {
            Complete();
        }

        return true;
    }

    std::expected<std::span<const uint8_t>, Error> ReceiveData() final
    {
        if (m_state != State::kDone)
        {
            return std::unexpected(m_state == State::kIdle ? Error::kIdle : Error::kInProgress);
        }

        m_state = State::kIdle;
        if (m_failed)
        {
            return std::unexpected(Error::kTransferFailed);
        }

        return m_data;
    }

    void Complete()
    {
        REQUIRE(m_state == State::kInProgress);
        m_state = State::kDone;
        m_notifier->Notify();
    }

    bool HasResult() const
    {
        return m_state == State::kDone;
    }

    bool InProgress() const
    {
        return m_state == State::kInProgress;
    }

    // Samples in raw 8-bit counts, as the sensor takes them
    void AddSamples(unsigned count, int8_t x, int8_t y, int8_t z)
    {
        REQUIRE(Operating());
        for (auto i = 0u; i < count; i++)
        {
            if (fifo.size() == 84)
            {
                fifo.pop_front();
            }
            fifo.push_back({x, y, z});
        }
        UpdateInterrupt();
    }

    void DetectMotion()
    {
        REQUIRE(Operating());
        if (registers[kCntl1] & 0x02)
        {
            m_motion_latched = true;
        }
        UpdateInterrupt();
    }

    // One of the position bits (TSCP). Latched if it's a change, to one which interrupts
    void SetPosition(uint8_t position)
    {
        REQUIRE(Operating());
        if ((registers[kCntl1] & 0x01) && position != registers[kTscp])
        {
            registers[kTscp] = position;
            m_tilt_latched |= (registers[kCntl2] & position) != 0;
        }
        UpdateInterrupt();
    }

    bool Operating() const
    {
        return registers[kCntl1] & 0x80;
    }

    std::array<uint8_t, 256> registers {};
    std::deque<std::array<int8_t, 3>> fifo;
    std::vector<std::pair<uint8_t, uint8_t>> writes;
    bool fail_transfers {false};
    bool hold_transfers {false};

private:
    enum class State
    {
        kIdle,
        kInProgress,
        kDone,
    };

    void Write(uint8_t reg, uint8_t value)
    {
        writes.emplace_back(reg, value);

        // Protected registers, except CNTL1.PC1 itself
        if (Operating() && reg != 0x3e && !(reg == kCntl1 && !(value & 0x80)))
        {
            FAIL("register ", int(reg), " written while operating");
        }
        if (reg == 0x3e)
        {
            fifo.clear();
        }
        else
        {
            registers[reg] = value;
        }
        UpdateInterrupt();
    }

    uint8_t Read(uint8_t reg)
    {
        uint8_t value = registers[reg];

        switch (reg)
        {
        case 0x13:
            value = (Watermark() ? 0x20 : 0) | (m_motion_latched ? 0x02 : 0) |
                    (m_tilt_latched ? 0x01 : 0);
            break;
        case 0x17:
            m_motion_latched = false;
            m_tilt_latched = false;
            break;
        case 0x3c:
            value = fifo.size() * 3;
            break;
        case 0x3f:
            REQUIRE(!fifo.empty());
            value = fifo.front()[m_fifo_byte];
            if (++m_fifo_byte == 3)
            {
                m_fifo_byte = 0;
                fifo.pop_front();
            }
            break;
        default:
            break;
        }
        UpdateInterrupt();

        return value;
    }

    bool Watermark() const
    {
        return (registers[kBufCntl2] & 0x80) && fifo.size() >= registers[kBufCntl1];
    }

    void UpdateInterrupt()
    {
        auto routing = registers[kInc4];
        auto active =
            Operating() && (registers[kInc1] & 0x20) &&
            (((routing & 0x20) && Watermark()) || ((routing & 0x02) && m_motion_latched) ||
             ((routing & 0x01) && m_tilt_latched));

        m_int1.SetState(active);
    }

    FakeGpio& m_int1;
    IEventNotifier* m_notifier {nullptr};
    std::vector<uint8_t> m_data;
    State m_state {State::kIdle};
    unsigned m_fifo_byte {0};
    bool m_failed {false};
    bool m_motion_latched {false};
    bool m_tilt_latched {false};
};

struct CollectedEvents
{
    std::vector<hal::IAccelerometer::Sample> samples;
    unsigned motion {0};
    unsigned turned_face_up {0};
    bool failed {false};
};

using Rate = hal::IAccelerometer::Rate;

class Fixture
{
public:
    Fixture()
    {
        notifier_cookie = accelerometer.AttachNotifier(notifier);
    }

    // Process until the bus is idle, as the thread would when notified
    CollectedEvents Run()
    {
        CollectedEvents out;

        for (auto i = 0; i < 100; i++)
        {
            auto events = accelerometer.Process();

            out.samples.insert(out.samples.end(), events.samples.begin(), events.samples.end());
            out.motion += events.motion;
            out.turned_face_up += events.turned_face_up;
            out.failed |= events.failed;

            if (!kx022.HasResult())
            {
                break;
            }
        }

        return out;
    }

    // At 12.5 Hz, with motion detection at 12.5 Hz over 80 ms if a threshold is given
    // At 12.5 Hz, with motion detection over 80 ms if a threshold is given
    CollectedEvents Stream(uint8_t watermark, std::optional<uint16_t> motion_threshold_mg = {})
    {
        if (motion_threshold_mg)
        {
            accelerometer.StreamWithMotion(Rate::k12_5Hz, watermark, *motion_threshold_mg, 80ms);
        }
        else
        {
            accelerometer.Stream(Rate::k12_5Hz, watermark);
        }
        return Run();
    }

    CollectedEvents
    WakeOnMotion(Rate rate, uint16_t threshold_mg = 500, milliseconds duration = 0ms)
    {
        accelerometer.WakeOnMotion(rate, threshold_mg, duration);
        return Run();
    }

    CollectedEvents Off()
    {
        accelerometer.Off();
        return Run();
    }

    FakeGpio int1;
    FakeKx022 kx022 {int1};
    CountingNotifier notifier;
    Kx022 accelerometer {kx022, int1};
    ListenerCookie notifier_cookie;
};

} // namespace

TEST_SUITE_BEGIN("kx022");

SCENARIO_METHOD(Fixture, "the KX022 is configured in standby")
{
    GIVEN("a device which identifies as a KX022")
    {
        WHEN("streaming with motion detection is configured")
        {
            auto events = Stream(10, 500);

            THEN("the registers are written in standby, and the device then started")
            {
                CHECK_FALSE(events.failed);
                REQUIRE(kx022.writes.size() > 2);
                CHECK(kx022.writes.front() == std::pair<uint8_t, uint8_t>(kCntl1, 0x00));
                CHECK(kx022.writes.back() == std::pair<uint8_t, uint8_t>(kCntl1, 0x82));
            }
            AND_THEN("the rates, interrupt, motion detection and FIFO are set up")
            {
                // 12.5 Hz
                CHECK(kx022.registers[kOdcntl] == 0x00);
                CHECK(kx022.registers[kCntl3] == 0x9c);
                // INT1 enabled, active high, latched. Watermark and motion routed to it
                CHECK(kx022.registers[kInc1] == 0x30);
                CHECK(kx022.registers[kInc4] == 0x22);
                // 0.5 g at 16 counts/g, and 80 ms at 12.5 Hz
                CHECK(kx022.registers[kAth] == 8);
                CHECK(kx022.registers[kWufc] == 1);
                // Enabled, 8-bit, stream mode
                CHECK(kx022.registers[kBufCntl1] == 10);
                CHECK(kx022.registers[kBufCntl2] == 0x81);
            }
        }

        WHEN("only motion detection is configured")
        {
            WakeOnMotion(Rate::k1_563Hz, 250, 1000ms);

            THEN("the FIFO is off, and motion is routed to INT1")
            {
                // 1.563 Hz for both
                CHECK(kx022.registers[kOdcntl] == 0x09);
                CHECK(kx022.registers[kCntl3] == 0x99);
                CHECK(kx022.registers[kInc4] == 0x02);
                CHECK(kx022.registers[kBufCntl2] == 0x00);
                CHECK(kx022.registers[kAth] == 4);
                CHECK(kx022.registers[kWufc] == 2);
                CHECK(kx022.registers[kCntl1] == 0x82);
            }
        }

        WHEN("it's turned off")
        {
            Stream(10, 500);
            Off();

            THEN("it's left in standby, with nothing routed to INT1")
            {
                CHECK(kx022.registers[kCntl1] == 0x00);
                CHECK(kx022.registers[kInc4] == 0x00);
            }
        }

        WHEN("each rate is configured")
        {
            THEN("it's used for both the samples (OSA) and the motion detection (OWUF)")
            {
                // OSA has the rates below 12.5 Hz after 1600 Hz
                constexpr std::array<std::pair<Rate, uint8_t>, 8> kExpectedOsa = {{
                    {Rate::k0_781Hz, 0x08},
                    {Rate::k1_563Hz, 0x09},
                    {Rate::k3_125Hz, 0x0a},
                    {Rate::k6_25Hz, 0x0b},
                    {Rate::k12_5Hz, 0x00},
                    {Rate::k25Hz, 0x01},
                    {Rate::k50Hz, 0x02},
                    {Rate::k100Hz, 0x03},
                }};

                for (auto owuf = 0u; auto [rate, osa] : kExpectedOsa)
                {
                    CAPTURE(owuf);
                    WakeOnMotion(rate);
                    CHECK(kx022.registers[kOdcntl] == osa);
                    CHECK(kx022.registers[kCntl3] == (0x98 | owuf));
                    owuf++;
                }
            }
        }
    }

    GIVEN("a KX023")
    {
        kx022.registers[0x0f] = 0x15;

        THEN("it's accepted as well")
        {
            auto events = Stream(10);

            CHECK_FALSE(events.failed);
            CHECK(kx022.Operating());
        }
    }

    GIVEN("an unknown device")
    {
        kx022.registers[0x0f] = 0x33;

        THEN("configuration fails without writing to it")
        {
            auto events = Stream(10);

            CHECK(events.failed);
            CHECK(kx022.writes.empty());
        }
    }
}

SCENARIO_METHOD(Fixture, "samples are read from the FIFO at the watermark")
{
    GIVEN("streaming with a watermark of 10 samples")
    {
        Stream(10);
        auto notifications = notifier.count;

        WHEN("fewer samples than the watermark are collected")
        {
            kx022.AddSamples(9, 0, 0, 64);

            THEN("there's no interrupt")
            {
                CHECK_FALSE(int1.state);
                CHECK(notifier.count == notifications);
                CHECK(Run().samples.empty());
            }
        }

        WHEN("the watermark is reached")
        {
            kx022.AddSamples(9, 0, 0, 64);
            kx022.AddSamples(1, -32, 16, 127);

            THEN("the thread is notified, and all samples are read in milli-g, oldest first")
            {
                CHECK(notifier.count > notifications);

                auto events = Run();

                REQUIRE(events.samples.size() == 10);
                CHECK(events.samples.front().x == 0);
                CHECK(events.samples.front().y == 0);
                CHECK(events.samples.front().z == 1000);
                CHECK(events.samples.back().x == -500);
                CHECK(events.samples.back().y == 250);
                CHECK(events.samples.back().z == 1984);
                CHECK(events.motion == 0);
            }
            AND_THEN("the FIFO is emptied, which releases the interrupt")
            {
                Run();

                CHECK(kx022.fifo.empty());
                CHECK_FALSE(int1.state);
            }
        }

        WHEN("the FIFO overflows before it's read")
        {
            kx022.AddSamples(100, 1, 2, 3);

            THEN("the newest 84 are read")
            {
                CHECK(Run().samples.size() == 84);
            }
        }

        WHEN("samples are requested before the watermark")
        {
            kx022.AddSamples(4, 0, 64, 0);
            accelerometer.RequestSamples();

            THEN("the collected samples are read")
            {
                auto events = Run();

                CHECK(events.samples.size() == 4);
                CHECK(kx022.fifo.empty());
            }
        }

        WHEN("samples are requested with an empty FIFO")
        {
            accelerometer.RequestSamples();

            THEN("there are no samples, and no read from the FIFO")
            {
                CHECK(Run().samples.empty());
            }
        }
    }
}

SCENARIO_METHOD(Fixture, "motion is reported")
{
    GIVEN("only motion detection")
    {
        WakeOnMotion(Rate::k3_125Hz);

        WHEN("the device detects motion")
        {
            kx022.DetectMotion();

            THEN("it's reported, and the interrupt released")
            {
                CHECK(int1.state);

                auto events = Run();

                CHECK(events.motion == 1);
                CHECK(events.samples.empty());
                CHECK_FALSE(int1.state);
            }
        }
    }

    GIVEN("streaming with motion detection")
    {
        Stream(20, 500);

        WHEN("motion is detected before the watermark")
        {
            kx022.AddSamples(5, 0, 0, 64);
            kx022.DetectMotion();

            THEN("motion is reported, with the samples so far")
            {
                auto events = Run();

                CHECK(events.motion == 1);
                CHECK(events.samples.size() == 5);
                CHECK(kx022.fifo.empty());
                CHECK_FALSE(int1.state);
            }
        }

        WHEN("motion is detected along with the watermark")
        {
            kx022.AddSamples(20, 0, 0, 64);
            kx022.DetectMotion();

            THEN("both are reported")
            {
                auto events = Run();

                CHECK(events.motion == 1);
                CHECK(events.samples.size() == 20);
                CHECK_FALSE(int1.state);
            }
        }
    }

    GIVEN("streaming without motion detection")
    {
        Stream(20);

        THEN("motion detection is off")
        {
            CHECK(kx022.registers[kCntl1] == 0x80);
            CHECK(kx022.registers[kInc4] == 0x20);
        }
    }
}

SCENARIO_METHOD(Fixture, "turning to face up is reported")
{
    constexpr uint8_t kLeft = 0x20;
    constexpr uint8_t kFaceDown = 0x02;
    constexpr uint8_t kFaceUp = 0x01;

    GIVEN("streaming with face-up detection")
    {
        // 45 degrees
        accelerometer.Stream(
            Rate::k12_5Hz, 20, hal::IAccelerometer::FaceUp {.duration = 300ms, .max_tilt_mg = 707});
        Run();

        THEN("the tilt detection is set up, for face-up only")
        {
            CHECK(kx022.registers[kCntl1] == 0x81);
            CHECK(kx022.registers[kCntl2] == 0x01);
            // Watermark and tilt
            CHECK(kx022.registers[kInc4] == 0x21);
            // 300 ms at 12.5 Hz, and sin(45) at 32 counts/g
            CHECK(kx022.registers[kTiltTimer] == 4);
            CHECK(kx022.registers[kTiltAngleLl] == 23);
        }

        WHEN("it's turned to face up")
        {
            kx022.AddSamples(5, 0, 0, 64);
            kx022.SetPosition(kFaceUp);

            THEN("it's reported once, with the samples so far, and the interrupt released")
            {
                CHECK(int1.state);

                auto events = Run();
                CHECK(events.turned_face_up == 1);
                CHECK(events.motion == 0);
                CHECK(events.samples.size() == 5);
                CHECK_FALSE(int1.state);
            }

            AND_WHEN("it stays that way until the watermark")
            {
                Run();
                kx022.AddSamples(20, 0, 0, 64);

                THEN("only the samples are reported")
                {
                    auto events = Run();

                    CHECK(events.turned_face_up == 0);
                    CHECK(events.samples.size() == 20);
                }
            }

            AND_WHEN("it's turned away and back")
            {
                Run();
                kx022.SetPosition(kLeft);
                CHECK_FALSE(int1.state);
                kx022.SetPosition(kFaceUp);

                THEN("it's reported again")
                {
                    CHECK(Run().turned_face_up == 1);
                }
            }

            AND_WHEN("it's turned away before the status is read")
            {
                kx022.SetPosition(kFaceDown);

                THEN("it's not reported")
                {
                    CHECK(Run().turned_face_up == 0);
                }
            }
        }

        WHEN("it's turned to another position")
        {
            kx022.SetPosition(kFaceDown);

            THEN("there's no interrupt")
            {
                CHECK_FALSE(int1.state);
            }
        }

        WHEN("only motion detection is configured after it")
        {
            WakeOnMotion(Rate::k3_125Hz);

            THEN("the tilt detection is off")
            {
                CHECK(kx022.registers[kCntl1] == 0x82);
                CHECK(kx022.registers[kInc4] == 0x02);
            }
        }
    }
}

SCENARIO_METHOD(Fixture, "the bus is used asynchronously")
{
    GIVEN("a configured device")
    {
        Stream(10);
        kx022.hold_transfers = true;

        WHEN("the watermark is reached, and the transfer is in progress")
        {
            kx022.AddSamples(10, 0, 0, 64);
            auto events = accelerometer.Process();

            THEN("nothing is reported until it completes")
            {
                CHECK(kx022.InProgress());
                CHECK(events.samples.empty());

                events = accelerometer.Process();
                CHECK(events.samples.empty());
                CHECK(kx022.InProgress());

                kx022.hold_transfers = false;
                kx022.Complete();
                CHECK(Run().samples.size() == 10);
            }
        }

        WHEN("a new configuration is requested while busy")
        {
            kx022.AddSamples(10, 0, 0, 64);
            accelerometer.Process();
            accelerometer.Stream(Rate::k12_5Hz, 30);

            THEN("it's applied after the transfer")
            {
                kx022.hold_transfers = false;
                kx022.Complete();
                Run();

                CHECK(kx022.registers[kBufCntl1] == 30);
            }
        }
    }
}

SCENARIO_METHOD(Fixture, "bus failures are reported")
{
    GIVEN("a device which doesn't respond")
    {
        kx022.fail_transfers = true;

        WHEN("it's configured")
        {
            auto events = Stream(10);

            THEN("the failure is reported")
            {
                CHECK(events.failed);
            }

            AND_WHEN("it responds again, and is configured again")
            {
                kx022.fail_transfers = false;
                events = Stream(10);

                THEN("it's identified and configured")
                {
                    CHECK_FALSE(events.failed);
                    CHECK(kx022.Operating());
                }
            }
        }
    }

    GIVEN("a configured device")
    {
        Stream(10);

        WHEN("reading the FIFO fails")
        {
            kx022.AddSamples(10, 0, 0, 64);
            kx022.fail_transfers = true;
            auto events = Run();

            THEN("the failure is reported, and the interrupt ignored until configured again")
            {
                CHECK(events.failed);
                CHECK(events.samples.empty());
                CHECK(int1.state);
                CHECK_FALSE(kx022.HasResult());

                kx022.fail_transfers = false;
                accelerometer.Process();
                CHECK_FALSE(kx022.HasResult());
            }
        }
    }
}

TEST_SUITE_END();
