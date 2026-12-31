#include "disk_volume_handler.hh"
#include "hal/mock/mock_disk_volume.hh"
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
        // As a card in a slot: Mounted if inserted, and gone when removed
        m_expectations.push_back(NAMED_ALLOW_CALL(volume, Mount())
                                     .SIDE_EFFECT(mount_count += inserted && !mounted)
                                     .SIDE_EFFECT(mounted = inserted)
                                     .RETURN(mounted));
        m_expectations.push_back(NAMED_ALLOW_CALL(volume, Unmount()).SIDE_EFFECT(mounted = false));
        m_expectations.push_back(NAMED_ALLOW_CALL(volume, IsMounted()).RETURN(mounted));
        m_expectations.push_back(NAMED_ALLOW_CALL(volume, IsPresent()).RETURN(inserted));
    }

    void Start()
    {
        job_pool.AttachPooledThread(std::make_unique<DiskVolumeHandler>(volume, state));
        SetThread(&job_pool);
        job_pool.Start("job_pool");
        RunLoopWhileReady();
    }

    bool inserted {false};
    bool mounted {false};
    unsigned mount_count {0};

    MockDiskVolume volume;
    ApplicationState state;
    JobPoolThread job_pool;

private:
    std::vector<std::unique_ptr<trompeloeil::expectation>> m_expectations;
};

} // namespace

TEST_SUITE_BEGIN("disk_volume_handler");

TEST_CASE_FIXTURE(Fixture, "a volume which is there at boot is mounted")
{
    inserted = true;
    Start();

    THEN("it's mounted directly")
    {
        CHECK(mount_count == 1);
        CHECK(state.Get<AS::disk_volume::mounted>());
    }

    WHEN("time passes")
    {
        AdvanceTimeAndRunLoop(DiskVolumeHandler::kMountRetryInterval * 4);

        THEN("it stays mounted, without remounting")
        {
            CHECK(mount_count == 1);
            CHECK(state.Get<AS::disk_volume::mounted>());
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the volume is mounted before the threads are started")
{
    // So that the threads can read their files when they start
    inserted = true;
    DiskVolumeHandler handler(volume, state);

    CHECK(state.Get<AS::disk_volume::mounted>());
}

TEST_CASE_FIXTURE(Fixture, "a volume which is missing at boot is mounted when inserted")
{
    Start();
    REQUIRE(state.Get<AS::disk_volume::mounted>() == false);

    WHEN("it's still missing after a while")
    {
        AdvanceTimeAndRunLoop(DiskVolumeHandler::kMountRetryInterval * 2);

        THEN("it's not mounted")
        {
            CHECK(mount_count == 0);
            CHECK(state.Get<AS::disk_volume::mounted>() == false);
        }
    }

    WHEN("it's inserted")
    {
        AdvanceTimeAndRunLoop(DiskVolumeHandler::kMountRetryInterval / 2);
        inserted = true;
        AdvanceTimeAndRunLoop(DiskVolumeHandler::kMountRetryInterval);

        THEN("it's mounted")
        {
            CHECK(mount_count == 1);
            CHECK(state.Get<AS::disk_volume::mounted>());
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "a removed volume is unmounted, and mounted again when re-inserted")
{
    inserted = true;
    Start();
    REQUIRE(state.Get<AS::disk_volume::mounted>());

    WHEN("it's removed")
    {
        inserted = false;
        AdvanceTimeAndRunLoop(DiskVolumeHandler::kPresenceCheckInterval);

        THEN("it's unmounted")
        {
            CHECK(mounted == false);
            CHECK(state.Get<AS::disk_volume::mounted>() == false);
        }

        AND_WHEN("it's inserted again")
        {
            inserted = true;
            AdvanceTimeAndRunLoop(DiskVolumeHandler::kMountRetryInterval);

            THEN("it's mounted again")
            {
                CHECK(mount_count == 2);
                CHECK(state.Get<AS::disk_volume::mounted>());
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "a volume which is replaced between the checks is remounted directly")
{
    inserted = true;
    Start();

    // E.g., an SD card which has been re-inserted needs initialization again, so the presence
    // check fails although a card is there
    auto r_replaced = NAMED_REQUIRE_CALL(volume, IsPresent()).RETURN(false);
    AdvanceTimeAndRunLoop(DiskVolumeHandler::kPresenceCheckInterval);

    CHECK(mount_count == 2);
    CHECK(state.Get<AS::disk_volume::mounted>());
}

TEST_SUITE_END();
