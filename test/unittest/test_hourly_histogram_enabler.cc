#include "hourly_histogram_enabler.hh"
#include "job_pool_thread.hh"
#include "mock_hourly_histogram.hh"
#include "test.hh"
#include "thread_fixture.hh"

namespace
{

constexpr uint32_t kTime = 1729771234;

class Fixture : public ThreadFixture
{
public:
    Fixture()
    {
        job_pool.AttachPooledThread(std::make_unique<HourlyHistogramEnabler>(
            state, HourlyHistogramEnabler::Histograms {histogram, other_histogram}));
        SetThread(&job_pool);

        job_pool.Start("job_pool");
    }

    void SetClock(uint32_t utc)
    {
        state.Set<AS::clock>(utc);
        RunLoopWhileReady();
    }

    ApplicationState state;
    MockHourlyHistogram histogram;
    MockHourlyHistogram other_histogram;

    JobPoolThread job_pool;
};

} // namespace

TEST_SUITE_BEGIN("hourly_histogram");

TEST_CASE_FIXTURE(Fixture, "the histograms aren't enabled before the clock is known")
{
    FORBID_CALL(histogram, Enable(_));
    FORBID_CALL(other_histogram, Enable(_));

    RunLoopWhileReady();
    AdvanceTimeAndRunLoop(1h);
    state.Set<AS::timezone>(60);
    RunLoopWhileReady();
}

TEST_CASE_FIXTURE(Fixture, "the histograms are enabled once in local time when the clock is known")
{
    state.Set<AS::timezone>(120);
    {
        REQUIRE_CALL(histogram, Enable(kTime + 2 * 60 * 60));
        REQUIRE_CALL(other_histogram, Enable(kTime + 2 * 60 * 60));
        SetClock(kTime);
    }

    // The thread has exited
    FORBID_CALL(histogram, Enable(_));
    FORBID_CALL(other_histogram, Enable(_));

    SetClock(kTime + 60);
    state.Set<AS::timezone>(60);
    AdvanceTimeAndRunLoop(1h);
}

TEST_CASE_FIXTURE(Fixture, "the histograms are enabled with a negative timezone")
{
    state.Set<AS::timezone>(-210);

    REQUIRE_CALL(histogram, Enable(kTime - 210 * 60));
    REQUIRE_CALL(other_histogram, Enable(kTime - 210 * 60));
    SetClock(kTime);
}

TEST_SUITE_END();
