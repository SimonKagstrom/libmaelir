#include "hal/mock/mock_wakeup_histogram.hh"
#include "job_pool_thread.hh"
#include "test.hh"
#include "thread_fixture.hh"
#include "wakeup_histogram_enabler.hh"

namespace
{

constexpr uint32_t kTime = 1729771234;

class Fixture : public ThreadFixture
{
public:
    Fixture()
    {
        job_pool.AttachPooledThread(
            std::make_unique<WakeupHistogramEnabler>(state, histogram));
        SetThread(&job_pool);

        job_pool.Start("job_pool");
    }

    void SetClock(uint32_t utc)
    {
        state.Set<AS::clock>(utc);
        RunLoopWhileReady();
    }

    ApplicationState state;
    MockWakeupHistogram histogram;

    JobPoolThread job_pool;
};

} // namespace

TEST_SUITE_BEGIN("wakeup_histogram");

TEST_CASE_FIXTURE(Fixture, "the histogram isn't enabled before the clock is known")
{
    FORBID_CALL(histogram, Enable(_));

    RunLoopWhileReady();
    AdvanceTimeAndRunLoop(1h);
    state.Set<AS::timezone>(60);
    RunLoopWhileReady();
}

TEST_CASE_FIXTURE(Fixture, "the histogram is enabled once, in local time, when the clock is known")
{
    state.Set<AS::timezone>(120);
    {
        REQUIRE_CALL(histogram, Enable(kTime + 2 * 60 * 60));
        SetClock(kTime);
    }

    // The thread has exited
    FORBID_CALL(histogram, Enable(_));

    SetClock(kTime + 60);
    state.Set<AS::timezone>(60);
    AdvanceTimeAndRunLoop(1h);
}

TEST_CASE_FIXTURE(Fixture, "the histogram is enabled with a negative timezone")
{
    state.Set<AS::timezone>(-210);

    REQUIRE_CALL(histogram, Enable(kTime - 210 * 60));
    SetClock(kTime);
}

TEST_SUITE_END();
