#include "clock_handler.hh"
#include "job_pool_thread.hh"
#include "test.hh"
#include "thread_fixture.hh"

namespace
{

// 34 seconds into a minute
constexpr uint32_t kTime = 1729771234;

constexpr uint32_t
Minute(uint32_t utc)
{
    return utc - utc % 60;
}

class Fixture : public ThreadFixture
{
public:
    Fixture()
    {
        // Pooled, like on the target. The job pool owns it from here on
        job_pool.AttachPooledThread(std::move(clock_handler_owner));
        SetThread(&job_pool);

        job_pool.Start("job_pool");
    }

    void SendTime(uint32_t utc, std::optional<int16_t> timezone_minutes = std::nullopt)
    {
        post_office.Send<MSG::network_time>({utc, timezone_minutes});
        RunLoopWhileReady();
    }

    // Like the GPS reader, which does this every second while there is a fix
    void SetGpsTime(uint32_t utc)
    {
        state.Set<AS::gps::utc>(utc);
        RunLoopWhileReady();
    }

    void SetStandbyMode(bool standby_mode)
    {
        state.Set<AS::standby_mode>(standby_mode);
        RunLoopWhileReady();
    }

    ApplicationState state;
    PostOffice<MSG::AllMessages> post_office;

    std::unique_ptr<ClockHandler> clock_handler_owner {
        std::make_unique<ClockHandler>(state, post_office)};

    JobPoolThread job_pool;
};

} // namespace

TEST_SUITE_BEGIN("clock_handler");

TEST_CASE_FIXTURE(Fixture, "the clock is not set before a time is received")
{
    AdvanceTimeAndRunLoop(5s);

    CHECK(state.Get<AS::clock>() == 0);
    CHECK(state.Get<AS::timezone>() == 0);
}

TEST_CASE_FIXTURE(Fixture, "the clock follows the network time")
{
    AdvanceTimeAndRunLoop(1s);

    WHEN("a network time with a timezone is received")
    {
        SendTime(kTime, 120);

        THEN("the clock and timezone are set immediately")
        {
            CHECK(state.Get<AS::clock>() == kTime);
            CHECK(state.Get<AS::timezone>() == 120);
        }

        AND_WHEN("the minute is almost complete")
        {
            AdvanceTimeAndRunLoop(25999ms);

            THEN("the clock is unchanged")
            {
                CHECK(state.Get<AS::clock>() == kTime);
            }

            AND_WHEN("the minute is complete")
            {
                AdvanceTimeAndRunLoop(1ms);

                THEN("the clock ticks")
                {
                    CHECK(state.Get<AS::clock>() == Minute(kTime) + 60);
                }

                AND_WHEN("another minute passes")
                {
                    AdvanceTimeAndRunLoop(59999ms);
                    CHECK(state.Get<AS::clock>() == Minute(kTime) + 60);
                    AdvanceTimeAndRunLoop(1ms);

                    THEN("the clock ticks again")
                    {
                        CHECK(state.Get<AS::clock>() == Minute(kTime) + 120);
                    }
                }
            }
        }

        AND_WHEN("an hour passes")
        {
            AdvanceTimeAndRunLoop(1h);

            THEN("the clock has not drifted")
            {
                CHECK(state.Get<AS::clock>() == Minute(kTime + 3600));
            }
        }

        AND_WHEN("time passes in uneven steps")
        {
            for (auto i = 0; i < 80; i++)
            {
                AdvanceTimeAndRunLoop(350ms);
            }

            THEN("the minute boundary is crossed at the right time")
            {
                // 28 seconds passed
                CHECK(state.Get<AS::clock>() == Minute(kTime) + 60);
            }
        }

        AND_WHEN("the clock thread runs late")
        {
            // E.g., a busy job pool. Only the time stamps matter
            AdvanceTime(28500ms);
            RunLoopWhileReady();

            THEN("the clock catches up")
            {
                CHECK(state.Get<AS::clock>() == kTime + 28);
            }

            AND_THEN("the next tick is at the minute boundary, without losing parts of seconds")
            {
                // 2.5 seconds into the minute
                AdvanceTimeAndRunLoop(57499ms);
                CHECK(state.Get<AS::clock>() == kTime + 28);
                AdvanceTimeAndRunLoop(1ms);
                CHECK(state.Get<AS::clock>() == Minute(kTime) + 120);
            }
        }

        AND_WHEN("a new, earlier, time without a timezone is received in the middle of a second")
        {
            AdvanceTimeAndRunLoop(500ms);
            // 40 seconds into a minute
            SendTime(1000);

            THEN("the clock is set back, but the timezone is kept")
            {
                CHECK(state.Get<AS::clock>() == 1000);
                CHECK(state.Get<AS::timezone>() == 120);
            }

            AND_THEN("the clock ticks at the minute boundary of the new time")
            {
                AdvanceTimeAndRunLoop(19999ms);
                CHECK(state.Get<AS::clock>() == 1000);
                AdvanceTimeAndRunLoop(1ms);
                CHECK(state.Get<AS::clock>() == 1020);
            }
        }

        AND_WHEN("a negative timezone is received")
        {
            SendTime(kTime, -210);

            THEN("it's set")
            {
                CHECK(state.Get<AS::timezone>() == -210);
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the clock follows the GPS time")
{
    AdvanceTimeAndRunLoop(1s);

    WHEN("a GPS time arrives in the middle of a second")
    {
        AdvanceTimeAndRunLoop(500ms);
        SetGpsTime(kTime);

        THEN("the clock is set immediately")
        {
            CHECK(state.Get<AS::clock>() == kTime);
        }

        AND_THEN("the clock ticks at the minute boundary of the GPS time")
        {
            AdvanceTimeAndRunLoop(25999ms);
            CHECK(state.Get<AS::clock>() == kTime);
            AdvanceTimeAndRunLoop(1ms);
            CHECK(state.Get<AS::clock>() == Minute(kTime) + 60);
        }

        AND_WHEN("the GPS time keeps arriving every second")
        {
            for (auto i = 1u; i <= 10; i++)
            {
                AdvanceTimeAndRunLoop(1s);
                SetGpsTime(kTime + i);
                REQUIRE(state.Get<AS::clock>() == kTime + i);
            }

            THEN("the clock follows it")
            {
                CHECK(state.Get<AS::clock>() == kTime + 10);
            }
        }

        AND_WHEN("the GPS time jumps forward")
        {
            AdvanceTimeAndRunLoop(200ms);
            SetGpsTime(kTime + 60);

            THEN("the clock follows it")
            {
                CHECK(state.Get<AS::clock>() == kTime + 60);
            }
        }

        AND_WHEN("the GPS time jumps back")
        {
            AdvanceTimeAndRunLoop(200ms);
            SetGpsTime(kTime - 60);

            THEN("the clock follows it")
            {
                CHECK(state.Get<AS::clock>() == kTime - 60);
            }
        }

        AND_WHEN("the fix is lost, so the GPS time is no longer updated")
        {
            AdvanceTimeAndRunLoop(1h);

            THEN("the clock keeps ticking, and isn't set back to the last GPS time")
            {
                CHECK(state.Get<AS::clock>() == Minute(kTime + 3600));
            }

            AND_WHEN("the fix comes back")
            {
                AdvanceTimeAndRunLoop(500ms);
                SetGpsTime(kTime + 3630);

                THEN("the clock follows the GPS time again")
                {
                    CHECK(state.Get<AS::clock>() == kTime + 3630);
                }
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the GPS time has priority over the network time")
{
    WHEN("the network time comes first")
    {
        SendTime(kTime, 60);

        AND_WHEN("a GPS time arrives")
        {
            SetGpsTime(kTime + 60);

            THEN("the GPS time is used, and the timezone is kept")
            {
                CHECK(state.Get<AS::clock>() == kTime + 60);
                CHECK(state.Get<AS::timezone>() == 60);
            }

            AND_WHEN("another network time arrives while there is a fix")
            {
                state.Set<AS::gps::status>(GpsStatus::kPositionValid);
                SendTime(kTime + 120, 120);

                THEN("only its timezone is used")
                {
                    CHECK(state.Get<AS::clock>() == kTime + 60);
                    CHECK(state.Get<AS::timezone>() == 120);
                }
            }

            AND_WHEN("another network time arrives without a fix")
            {
                state.Set<AS::gps::status>(GpsStatus::kNoFix);
                SendTime(kTime + 120, 120);

                THEN("it's used")
                {
                    CHECK(state.Get<AS::clock>() == kTime + 120);
                    CHECK(state.Get<AS::timezone>() == 120);
                }
            }
        }
    }

    WHEN("the GPS time comes first, with a fix")
    {
        state.Set<AS::gps::status>(GpsStatus::kPositionValid);
        SetGpsTime(kTime);
        SendTime(1000, 120);

        THEN("only the timezone is taken from the network time")
        {
            CHECK(state.Get<AS::clock>() == kTime);
            CHECK(state.Get<AS::timezone>() == 120);
        }

        AND_WHEN("the fix is lost, and a network time arrives")
        {
            state.Set<AS::gps::status>(GpsStatus::kSilent);
            SendTime(1000, 60);

            THEN("the network time is used")
            {
                CHECK(state.Get<AS::clock>() == 1000);
                CHECK(state.Get<AS::timezone>() == 60);
            }

            AND_WHEN("the fix comes back")
            {
                state.Set<AS::gps::status>(GpsStatus::kPositionValid);
                SetGpsTime(kTime + 5);

                THEN("the GPS time is used again")
                {
                    CHECK(state.Get<AS::clock>() == kTime + 5);
                }
            }
        }
    }

    WHEN("there is a valid position, but no GPS time")
    {
        // E.g., demo mode, or a GPS with week rollover dates (which are dropped)
        state.Set<AS::gps::status>(GpsStatus::kPositionValid);
        SendTime(kTime, 120);

        THEN("the network time is used")
        {
            CHECK(state.Get<AS::clock>() == kTime);
            CHECK(state.Get<AS::timezone>() == 120);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the clock doesn't tick in standby mode")
{
    SendTime(kTime);

    WHEN("standby mode is entered")
    {
        SetStandbyMode(true);
        AdvanceTimeAndRunLoop(1h);

        THEN("the clock is unchanged")
        {
            CHECK(state.Get<AS::clock>() == kTime);
        }

        AND_WHEN("standby mode is left in the middle of a second")
        {
            AdvanceTimeAndRunLoop(500ms);
            SetStandbyMode(false);

            THEN("the clock is updated immediately, to the second")
            {
                CHECK(state.Get<AS::clock>() == kTime + 3600);
            }

            AND_THEN("it ticks at the next minute boundary again")
            {
                AdvanceTimeAndRunLoop(25499ms);
                CHECK(state.Get<AS::clock>() == kTime + 3600);
                AdvanceTimeAndRunLoop(1ms);
                CHECK(state.Get<AS::clock>() == Minute(kTime + 3600) + 60);
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "standby mode before a time is received")
{
    AdvanceTimeAndRunLoop(5s);
    SetStandbyMode(true);
    AdvanceTimeAndRunLoop(1h);
    SetStandbyMode(false);

    THEN("the clock stays unset")
    {
        CHECK(state.Get<AS::clock>() == 0);

        AdvanceTimeAndRunLoop(1h);
        CHECK(state.Get<AS::clock>() == 0);
    }

    AND_WHEN("a time is received")
    {
        SendTime(kTime);
        AdvanceTimeAndRunLoop(26s);

        THEN("the clock ticks normally")
        {
            CHECK(state.Get<AS::clock>() == Minute(kTime) + 60);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the clock handles the time stamp wrapping")
{
    // The millisecond time stamp is a uint32_t, so it wraps after ~49 days
    SetTime(milliseconds(std::numeric_limits<uint32_t>::max()) - 499ms);
    SendTime(kTime);

    WHEN("the time stamp wraps")
    {
        // 26 seconds later, i.e., at the next minute
        SetTime(25499ms);
        RunLoopWhileReady();
        CHECK(state.Get<AS::clock>() == kTime);

        SetTime(25500ms);
        RunLoopWhileReady();

        THEN("the clock ticks normally")
        {
            CHECK(state.Get<AS::clock>() == Minute(kTime) + 60);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the uptime is updated once a minute")
{
    // The time stamp starts at 10 seconds in the fixture
    CHECK(state.Get<AS::uptime>() == 0s);

    AdvanceTimeAndRunLoop(59999ms);
    CHECK(state.Get<AS::uptime>() == 0s);
    AdvanceTimeAndRunLoop(1ms);
    CHECK(state.Get<AS::uptime>() == 70s);
    AdvanceTimeAndRunLoop(10min);
    CHECK(state.Get<AS::uptime>() == 670s);
    CHECK(state.Get<AS::clock>() == 0);

    WHEN("the time is received")
    {
        SendTime(kTime);

        THEN("it's updated together with the clock")
        {
            CHECK(state.Get<AS::uptime>() == 670s);
            AdvanceTimeAndRunLoop(26s);
            CHECK(state.Get<AS::uptime>() == 696s);
            CHECK(state.Get<AS::clock>() == Minute(kTime) + 60);
            AdvanceTimeAndRunLoop(1min);
            CHECK(state.Get<AS::uptime>() == 756s);
        }
    }

    WHEN("the GPS sets the time each second")
    {
        for (auto i = 0; i < 300; i++)
        {
            AdvanceTimeAndRunLoop(990ms);
            SetGpsTime(kTime + i);
            AdvanceTimeAndRunLoop(10ms);
        }

        THEN("it's still updated")
        {
            CHECK(state.Get<AS::uptime>() > 900s);
            CHECK(state.Get<AS::uptime>() <= 970s);
        }
    }

    WHEN("standby mode is entered")
    {
        SetStandbyMode(true);
        AdvanceTimeAndRunLoop(8h);

        THEN("it isn't updated, so that the CPU can sleep")
        {
            CHECK(state.Get<AS::uptime>() == 670s);
            CHECK(NextWakeupTime() == std::nullopt);
        }

        AND_WHEN("it's left")
        {
            SetStandbyMode(false);

            THEN("it's updated immediately, and then once a minute")
            {
                CHECK(state.Get<AS::uptime>() == 670s + 8h);
                AdvanceTimeAndRunLoop(1min);
                CHECK(state.Get<AS::uptime>() == 730s + 8h);
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the uptime continues when the time stamp wraps")
{
    constexpr auto kLast = milliseconds(std::numeric_limits<uint32_t>::max());

    // Every 20 days, as when leaving standby mode. It wraps after ~49 days
    for (auto i = 1; i <= 10; i++)
    {
        SetStandbyMode(true);
        AdvanceTime(24h * 20);
        SetStandbyMode(false);
        CHECK(state.Get<AS::uptime>() == 10s + 24h * 20 * i);
    }
    CHECK(state.Get<AS::uptime>() > std::chrono::duration_cast<seconds>(kLast));
}
