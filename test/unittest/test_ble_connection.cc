#include "ble_connection.hh"
#include "ble_server_stub.hh"
#include "job_pool_thread.hh"
#include "test.hh"
#include "thread_fixture.hh"

namespace
{

class Fixture : public ThreadFixture
{
public:
    Fixture()
    {
        ble_pool.AttachPooledThread(std::make_unique<BleConnection>(srv, state));
        SetThread(&ble_pool);
    }

    BleServerStub srv;
    ApplicationState state;

    JobPoolThread ble_pool;
};

} // namespace

TEST_SUITE_BEGIN("ble_connection");

TEST_CASE_FIXTURE(Fixture, "the BLE connection state is tracked")
{
    ble_pool.Start("ble");
    RunLoopWhileReady();
    REQUIRE(state.Get<AS::bluetooth::connected>() == false);

    WHEN("the phone connects")
    {
        srv.SetConnected(true);
        RunLoopWhileReady();

        THEN("the state is updated")
        {
            CHECK(state.Get<AS::bluetooth::connected>() == true);
        }

        AND_WHEN("it disconnects")
        {
            srv.SetConnected(false);
            RunLoopWhileReady();

            THEN("the state is updated again")
            {
                CHECK(state.Get<AS::bluetooth::connected>() == false);
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the BLE server is enabled by the application state")
{
    GIVEN("BLE enabled at startup")
    {
        ble_pool.Start("ble");
        RunLoopWhileReady();
        REQUIRE(srv.enabled_at_start == true);

        WHEN("it's disabled")
        {
            state.Set<AS::bluetooth::enabled>(false);
            RunLoopWhileReady();

            THEN("the server is disabled")
            {
                CHECK(srv.enabled == false);
            }

            AND_WHEN("it's enabled again")
            {
                state.Set<AS::bluetooth::enabled>(true);
                RunLoopWhileReady();

                THEN("the server is enabled")
                {
                    CHECK(srv.enabled == true);
                }
            }
        }
    }

    GIVEN("BLE disabled at startup")
    {
        state.Set<AS::bluetooth::enabled>(false);
        ble_pool.Start("ble");
        RunLoopWhileReady();

        THEN("the server is disabled before it starts")
        {
            CHECK(srv.enabled_at_start == false);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the BLE server is polled only if it needs it")
{
    GIVEN("a server which needs polling")
    {
        srv.poll_interval = 20ms;
        ble_pool.Start("ble");
        RunLoopWhileReady();

        WHEN("time passes")
        {
            const auto polls = srv.polls;
            AdvanceTimeAndRunLoop(200ms);

            THEN("it's polled periodically")
            {
                CHECK(srv.polls - polls >= 10);
            }
        }
    }

    GIVEN("a server which notifies instead")
    {
        ble_pool.Start("ble");
        RunLoopWhileReady();
        REQUIRE(srv.notifier);

        WHEN("time passes")
        {
            const auto polls = srv.polls;
            AdvanceTimeAndRunLoop(10s);

            THEN("it isn't polled, and the thread doesn't wake up")
            {
                CHECK(srv.polls == polls);
                CHECK(NextWakeupTime() == std::nullopt);
            }
        }

        WHEN("the server notifies")
        {
            const auto polls = srv.polls;
            srv.notifier->Notify();
            RunLoopWhileReady();

            THEN("the events are handled")
            {
                CHECK(srv.polls == polls + 1);
            }
        }

        WHEN("handling the events asks to be called again later, e.g., to slow the advertising")
        {
            srv.poll_interval = 30s;
            srv.notifier->Notify();
            RunLoopWhileReady();
            srv.poll_interval = std::nullopt;
            const auto polls = srv.polls;

            THEN("it's called again then, and not after that")
            {
                AdvanceTimeAndRunLoop(29s);
                CHECK(srv.polls == polls);

                // Also from the activation, which the timer causes
                AdvanceTimeAndRunLoop(1s);
                const auto polls_then = srv.polls;
                CHECK(polls_then > polls);

                AdvanceTimeAndRunLoop(1min);
                CHECK(srv.polls == polls_then);
                CHECK(NextWakeupTime() == std::nullopt);
            }
        }
    }
}

TEST_SUITE_END();
