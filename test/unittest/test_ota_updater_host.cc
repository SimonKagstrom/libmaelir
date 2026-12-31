#include "ota_updater_host.hh"
#include "thread_fixture.hh"

namespace
{

constexpr auto kUploadTime = OtaUpdaterHost::kPercentInterval * 100;

class Fixture : public ThreadFixture
{
public:
    Fixture()
    {
        SetThread(&host);
        host.Start("ota_updater_host");
        RunLoopWhileReady();
    }

    void Update()
    {
        progress = std::nullopt;
        updater.Update([this](auto percent) { progress = percent; });
        RunLoopWhileReady();
    }

    OtaUpdaterHost host {false, "Send it"};
    // As used by OtaUpdater
    hal::IOtaUpdater& updater {host};
    std::optional<uint8_t> progress;
};

} // namespace

TEST_SUITE_BEGIN("ota_updater_host");

TEST_CASE_FIXTURE(Fixture, "the host updater has the instructions it's created with")
{
    CHECK(updater.GetInstructions() == "Send it");
}

TEST_CASE_FIXTURE(TimeFixture, "the host updater is newly updated until marked as valid")
{
    OtaUpdaterHost host(true, "");
    hal::IOtaUpdater& updater = host;

    CHECK(updater.ApplicationHasBeenUpdated());
    updater.MarkApplicationAsValid();
    CHECK_FALSE(updater.ApplicationHasBeenUpdated());
}

TEST_CASE_FIXTURE(Fixture, "the host update starts with the upload")
{
    GIVEN("no update is accepted")
    {
        THEN("uploads are ignored, also later")
        {
            host.StartUpload();
            AdvanceTimeAndRunLoop(kUploadTime);
            Update();
            AdvanceTimeAndRunLoop(kUploadTime);
            CHECK(progress == std::nullopt);
        }
    }

    GIVEN("an update is accepted")
    {
        Update();

        THEN("nothing happens before the upload")
        {
            AdvanceTimeAndRunLoop(1h);
            CHECK(progress == std::nullopt);
        }

        WHEN("the firmware is uploaded")
        {
            host.StartUpload();
            AdvanceTimeAndRunLoop(kUploadTime / 2);

            THEN("the progress is reported until it's done")
            {
                REQUIRE(progress);
                CHECK(*progress > 0);
                CHECK(*progress < 100);

                AdvanceTimeAndRunLoop(kUploadTime);
                CHECK(progress == 100);
                CHECK(NextWakeupTime() == std::nullopt);
            }

            THEN("another upload doesn't restart it")
            {
                const auto before = progress;

                host.StartUpload();
                RunLoopWhileReady();
                CHECK(progress >= before);
            }

            AND_WHEN("the update is stopped")
            {
                updater.Stop();
                progress = std::nullopt;

                THEN("there's no more progress")
                {
                    AdvanceTimeAndRunLoop(kUploadTime);
                    CHECK(progress == std::nullopt);
                }

                THEN("a new update waits for a new upload")
                {
                    AdvanceTimeAndRunLoop(OtaUpdaterHost::kPercentInterval);
                    Update();
                    AdvanceTimeAndRunLoop(kUploadTime);
                    CHECK(progress == std::nullopt);

                    host.StartUpload();
                    AdvanceTimeAndRunLoop(kUploadTime);
                    CHECK(progress == 100);
                }
            }
        }
    }
}

TEST_SUITE_END();
