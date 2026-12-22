#include "active_time_recorder.hh"
#include "job_pool_thread.hh"
#include "mock_hourly_histogram.hh"
#include "test.hh"
#include "thread_fixture.hh"

namespace
{

using Flag = AS::bluetooth::connected;

class Fixture : public ThreadFixture
{
public:
    void Start()
    {
        job_pool.AttachPooledThread(std::make_unique<ActiveTimeRecorder<Flag>>(state, histogram));
        SetThread(&job_pool);

        job_pool.Start("job_pool");
        RunLoopWhileReady();
    }

    void SetFlag(bool value)
    {
        state.Set<Flag>(value);
        RunLoopWhileReady();
    }

    ApplicationState state;
    MockHourlyHistogram histogram;

    JobPoolThread job_pool;
};

} // namespace

TEST_SUITE_BEGIN("hourly_histogram");

TEST_CASE_FIXTURE(Fixture, "nothing is added while the parameter is false")
{
    FORBID_CALL(histogram, Add(_));

    Start();
    AdvanceTimeAndRunLoop(2h);
    SetFlag(false);
    AdvanceTimeAndRunLoop(1h);
}

TEST_CASE_FIXTURE(Fixture, "the seconds the parameter is true are added")
{
    Start();

    WHEN("it's true for a while")
    {
        SetFlag(true);
        AdvanceTimeAndRunLoop(10s);

        THEN("the seconds are added when it becomes false")
        {
            REQUIRE_CALL(histogram, Add(10u));
            SetFlag(false);
        }
    }

    WHEN("it's true for parts of seconds")
    {
        SetFlag(true);
        AdvanceTimeAndRunLoop(1500ms);
        {
            REQUIRE_CALL(histogram, Add(1u));
            SetFlag(false);
        }
        AdvanceTimeAndRunLoop(10s);

        THEN("the parts are kept until they make up a whole second")
        {
            SetFlag(true);
            AdvanceTimeAndRunLoop(400ms);
            {
                FORBID_CALL(histogram, Add(_));
                SetFlag(false);
            }

            SetFlag(true);
            AdvanceTimeAndRunLoop(100ms);
            {
                REQUIRE_CALL(histogram, Add(1u));
                SetFlag(false);
            }
        }
    }

    WHEN("it's true for longer than the add period")
    {
        SetFlag(true);

        THEN("the time is also added periodically")
        {
            {
                REQUIRE_CALL(histogram, Add(60u)).TIMES(2);
                AdvanceTimeAndRunLoop(2min + 30s);
            }

            REQUIRE_CALL(histogram, Add(30u));
            SetFlag(false);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "a parameter which is true from the start is counted from then")
{
    state.Set<Flag>(true);
    Start();
    AdvanceTimeAndRunLoop(20s);

    REQUIRE_CALL(histogram, Add(20u));
    SetFlag(false);
}

TEST_SUITE_END();
