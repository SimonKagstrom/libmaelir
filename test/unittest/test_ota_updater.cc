#include "hal/mock/mock_ota_updater.hh"
#include "job_pool_thread.hh"
#include "ota_updater.hh"
#include "test.hh"
#include "thread_fixture.hh"

namespace
{

constexpr auto kTimeout = 10min;

class Fixture : public ThreadFixture
{
public:
    void Start(bool newly_updated, std::optional<milliseconds> timeout = kTimeout)
    {
        ALLOW_CALL(updater, ApplicationHasBeenUpdated()).RETURN(newly_updated);

        job_pool.AttachPooledThread(
            std::make_unique<OtaUpdater>(updater, state, post_office, timeout));
        SetThread(&job_pool);

        job_pool.Start("job_pool");
        RunLoopWhileReady();
    }

    void SetActive(bool active)
    {
        state.Set<AS::ota::active>(active);
        RunLoopWhileReady();
    }

    void ExpectStartUpdate()
    {
        REQUIRE_CALL(updater, Update(_)).LR_SIDE_EFFECT(report_progress = _1);
        SetActive(true);
    }

    void ReportProgress(uint8_t progress)
    {
        report_progress(progress);
        RunLoopWhileReady();
    }

    void SendIsValid()
    {
        post_office.Send<MSG::application_is_valid>();
        RunLoopWhileReady();
    }

    // Before the job pool, which owns the OtaUpdater
    MockOtaUpdater updater;
    ApplicationState state;
    PostOffice<MSG::AllMessages> post_office;
    std::function<void(uint8_t)> report_progress;

    JobPoolThread job_pool;
};

} // namespace

TEST_SUITE_BEGIN("ota_updater");

TEST_CASE_FIXTURE(Fixture, "a new application is marked as valid when told to")
{
    GIVEN("a newly updated application")
    {
        Start(true);
        CHECK(state.Get<AS::ota::application_updated>());

        WHEN("nothing is sent")
        {
            THEN("it's never marked as valid")
            {
                FORBID_CALL(updater, MarkApplicationAsValid());
                AdvanceTimeAndRunLoop(1h);
            }
        }

        WHEN("it's reported as valid")
        {
            {
                REQUIRE_CALL(updater, MarkApplicationAsValid());
                SendIsValid();
            }

            THEN("it's marked only once")
            {
                FORBID_CALL(updater, MarkApplicationAsValid());
                SendIsValid();
            }
        }
    }

    GIVEN("an application which is not newly updated")
    {
        Start(false);
        CHECK_FALSE(state.Get<AS::ota::application_updated>());

        THEN("there's nothing to mark")
        {
            FORBID_CALL(updater, MarkApplicationAsValid());
            SendIsValid();
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "updates are accepted while active")
{
    Start(false);

    WHEN("not activated")
    {
        THEN("no update is accepted, and there's nothing to wake up for")
        {
            FORBID_CALL(updater, Update(_));
            AdvanceTimeAndRunLoop(1h);
            CHECK(NextWakeupTime() == std::nullopt);
        }
    }

    WHEN("activated")
    {
        ExpectStartUpdate();
        CHECK(state.Get<AS::ota::progress>() == 0);

        THEN("the progress is reported")
        {
            ReportProgress(1);
            CHECK(state.Get<AS::ota::progress>() == 1);
            ReportProgress(100);
            CHECK(state.Get<AS::ota::progress>() == 100);
        }

        AND_WHEN("it's deactivated during the update")
        {
            ReportProgress(50);
            {
                REQUIRE_CALL(updater, Stop());
                SetActive(false);
            }

            THEN("the progress is cleared")
            {
                CHECK(state.Get<AS::ota::progress>() == 0);
            }

            THEN("the timeout doesn't stop it again")
            {
                FORBID_CALL(updater, Stop());
                AdvanceTimeAndRunLoop(kTimeout * 2);
            }

            THEN("it can be activated again")
            {
                ExpectStartUpdate();
                ReportProgress(1);
                CHECK(state.Get<AS::ota::progress>() == 1);
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "an update without progress times out")
{
    GIVEN("a timeout")
    {
        Start(false);
        ExpectStartUpdate();

        WHEN("nothing is uploaded")
        {
            AdvanceTimeAndRunLoop(kTimeout - 1ms);
            REQUIRE(state.Get<AS::ota::active>() == true);

            THEN("it's deactivated at the timeout")
            {
                REQUIRE_CALL(updater, Stop());
                AdvanceTimeAndRunLoop(1ms);
                CHECK(state.Get<AS::ota::active>() == false);
            }
        }

        WHEN("there's progress before the timeout")
        {
            AdvanceTimeAndRunLoop(kTimeout - 1ms);
            ReportProgress(1);
            AdvanceTimeAndRunLoop(kTimeout - 1ms);

            THEN("the timeout starts over")
            {
                CHECK(state.Get<AS::ota::active>() == true);

                REQUIRE_CALL(updater, Stop());
                AdvanceTimeAndRunLoop(1ms);
                CHECK(state.Get<AS::ota::active>() == false);
            }
        }
    }

    GIVEN("no timeout")
    {
        Start(false, std::nullopt);
        ExpectStartUpdate();

        THEN("it stays active")
        {
            AdvanceTimeAndRunLoop(24h);
            CHECK(state.Get<AS::ota::active>() == true);
        }
    }
}

TEST_SUITE_END();
