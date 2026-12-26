#include "gadget_bridge_fixture.hh"
#include "json_object.hh"
#include "mock_filesystem.hh"

#include <algorithm>
#include <numeric>
#include <ranges>

namespace
{

constexpr auto kPointsPerMessage = GadgetBridgeTracks::kPointsPerMessage;
constexpr auto kInterval = GadgetBridgeTracks::kMessageInterval;

constexpr auto kHeader = "Time,Latitude,Longitude,Altitude,Heartrate,Steps\n";

constexpr auto kFirst = TrackPoint {
    .utc = 1798279200,
    .position = {.latitude = 59.3293f, .longitude = 18.0686f},
    .altitude = 25.5f,
    .hdop = 1.5f,
    .heart_rate = 150,
};

// The filesystem must exist before the base
struct FilesystemHolder
{
    FilesystemHolder()
    {
        mock_filesystem::Clear();
    }

    ~FilesystemHolder()
    {
        mock_filesystem::Clear();
    }

    Filesystem filesystem {"/lfs"};
};

class TracksFixture : public FilesystemHolder, public Fixture
{
public:
    TracksFixture()
        : Fixture(GadgetBridgeTracks::Storage {
              .filesystem = filesystem, .directory = "tracks", .extension = ".trk"})
    {
        ble_pool.Start("ble");
        state.Set<AS::bluetooth::connected>(true);
        // Until everything unrelated has been sent
        AdvanceTimeAndRunLoop(GadgetBridgeCalendar::kSyncDelay);
        REQUIRE(TakeText().contains("force_calendar_sync"));
    }

    // With the point repeated each second
    void AddTrack(std::string_view path, uint32_t points, TrackPoint point = kFirst)
    {
        std::vector<TrackRecord> records;
        for (auto i = 0u; i < points; i++)
        {
            records.emplace_back(point);
            point.utc++;
        }

        auto writer = TrackFileWriter::Open(filesystem, path);
        REQUIRE(writer);
        REQUIRE(writer->Write(records));
    }

    // With the total steps of each point
    void AddTrackWithSteps(std::string_view path, const std::vector<uint32_t>& totals)
    {
        auto point = kFirst;
        for (auto total : totals)
        {
            point.steps = total;
            AddTrack(path, 1, point);
            point.utc++;
        }
    }

    // The last column of each line
    std::vector<uint32_t> FetchSteps(const std::string& id)
    {
        const auto csv = Fetch(id);
        REQUIRE(csv.starts_with(kHeader));

        std::vector<uint32_t> out;
        for (auto pos = csv.find('\n'); pos != csv.size() - 1;)
        {
            pos = csv.find('\n', pos + 1);
            out.push_back(std::stoul(csv.substr(csv.rfind(',', pos) + 1)));
        }

        return out;
    }

    void Receive(const std::string& json)
    {
        srv.Inject(kRxCharacteristicUuid, "\x10GB(" + json + ")\n");
        RunLoopWhileReady();
    }

    // What's been sent since the last call
    std::string TakeText()
    {
        return std::exchange(srv.notified[hal::detail::StringToUuid128(kTxCharacteristicUuid)[0]],
                             "");
    }

    std::vector<JsonObject> TakeMessages()
    {
        const auto text = TakeText();

        std::vector<JsonObject> out;
        for (auto line : std::views::split(text, std::string_view("\r\n")))
        {
            if (!line.empty())
            {
                auto json = JsonObject::Parse(std::string_view(line.begin(), line.end()));
                REQUIRE(json);
                out.push_back(std::move(*json));
            }
        }

        return out;
    }

    // As Gadgetbridge: collect the lines until a message without them
    std::string Fetch(const std::string& id)
    {
        Receive("{\"t\":\"fetchRec\",\"id\":\"" + id + "\",\"last\":\"true\"}");

        std::string out = "not erased";
        auto count = 0u;
        while (true)
        {
            for (const auto& message : TakeMessages())
            {
                CHECK(message.Get<std::string>("t") == "actTrk");
                CHECK(message.Get<std::string>("log") == id);
                REQUIRE(message.Get<uint32_t>("cnt") == count);
                count++;

                const auto lines = message.Get<std::string>("lines");
                if (!lines)
                {
                    return out;
                }
                out = *lines == "erase" ? "" : out + *lines;
            }

            // Gadgetbridge gives up without messages
            REQUIRE(NextWakeupTime());
            REQUIRE(*NextWakeupTime() < 5s);
            AdvanceTimeAndRunLoop(*NextWakeupTime());
        }
    }
};

} // namespace

TEST_SUITE_BEGIN("gadget_bridge_tracks");

TEST_CASE_FIXTURE(TracksFixture, "the tracks are listed for Gadgetbridge")
{
    WHEN("there are no tracks")
    {
        Receive(R"({"t":"listRecs","id":"19700101a"})");

        THEN("the list is empty")
        {
            CHECK(TakeText() == "{\"t\":\"actTrksList\",\"list\":[]}\r\n");
        }
    }

    GIVEN("some tracks")
    {
        AddTrack("tracks/20261224a.trk", 1);
        AddTrack("tracks/20261226a.trk", 1);
        AddTrack("tracks/20261226b.trk", 1);
        // Being recorded
        AddTrack("tracks/current/20261227a.trk", 1);
        mock_filesystem::SetFile("tracks/20261228a.txt", "something else");

        WHEN("nothing has been synced")
        {
            // The default in Gadgetbridge
            Receive(R"({"t":"listRecs","id":"19700101a"})");

            THEN("all finished tracks are listed, with the oldest first")
            {
                CHECK(TakeText() == "{\"t\":\"actTrksList\",\"list\":[\"20261224a\",\"20261226a\","
                                    "\"20261226b\"]}\r\n");
            }
        }

        WHEN("some have been synced")
        {
            Receive(R"({"t":"listRecs","id":"20261226a"})");

            THEN("only the later ones are listed")
            {
                CHECK(TakeText() == "{\"t\":\"actTrksList\",\"list\":[\"20261226b\"]}\r\n");
            }
        }

        WHEN("all have been synced")
        {
            Receive(R"({"t":"listRecs","id":"20261226b"})");

            THEN("the list is empty")
            {
                CHECK(TakeText() == "{\"t\":\"actTrksList\",\"list\":[]}\r\n");
            }
        }

        WHEN("there's no id in the request")
        {
            Receive(R"({"t":"listRecs"})");

            THEN("all are listed")
            {
                CHECK(TakeMessages().at(0).GetArray<std::string>("list").size() == 3);
            }
        }
    }
}

TEST_CASE_FIXTURE(TracksFixture, "a track is sent to Gadgetbridge as CSV")
{
    GIVEN("a short track")
    {
        AddTrack("tracks/20261226a.trk", 2);

        WHEN("it's fetched")
        {
            Receive(R"({"t":"fetchRec","id":"20261226a","last":"true"})");
            AdvanceTimeAndRunLoop(3 * kInterval);

            THEN("the old one is erased, the lines are sent, and then the end")
            {
                CHECK(TakeText() == R"({"t":"actTrk","log":"20261226a","cnt":0,"lines":"erase"})"
                                    "\r\n"
                                    R"({"t":"actTrk","log":"20261226a","cnt":1,"lines":)"
                                    R"("Time,Latitude,Longitude,Altitude,Heartrate,Steps\n)"
                                    R"(1798279200,59.329300,18.068600,25.5,150,0\n)"
                                    R"(1798279201,59.329300,18.068600,25.5,150,0\n"})"
                                    "\r\n"
                                    R"({"t":"actTrk","log":"20261226a","cnt":2})"
                                    "\r\n");
            }

            AND_WHEN("time passes")
            {
                TakeText();
                AdvanceTimeAndRunLoop(10s);

                THEN("nothing more is sent")
                {
                    CHECK(TakeText().empty());
                }
            }
        }
    }

    GIVEN("a track without altitude and heart rate, in the south west")
    {
        AddTrack("tracks/20261226a.trk",
                 1,
                 {.utc = 1798279200, .position = {.latitude = -33.5f, .longitude = -70.25f}});

        THEN("the fields are blank")
        {
            CHECK(Fetch("20261226a") ==
                  std::string(kHeader) + "1798279200,-33.500000,-70.250000,,,0\n");
        }
    }

    GIVEN("tracks around the size of a message")
    {
        for (auto points : {0,
                            1,
                            kPointsPerMessage - 1,
                            kPointsPerMessage,
                            kPointsPerMessage + 1,
                            5 * kPointsPerMessage + 3})
        {
            CAPTURE(points);

            auto expected = std::string(kHeader);
            for (auto i = 0; i < points; i++)
            {
                expected += std::to_string(kFirst.utc + i) + ",59.329300,18.068600,25.5,150,0\n";
            }

            const auto id = "track" + std::to_string(points);
            AddTrack("tracks/" + id + ".trk", points);

            CHECK(Fetch(id) == expected);
        }
    }
}

TEST_CASE_FIXTURE(TracksFixture, "the steps are spread out over the points")
{
    using Steps = std::vector<uint32_t>;
    constexpr auto kPath = "tracks/a.trk";

    WHEN("there are steps now and then")
    {
        AddTrackWithSteps(kPath, {0, 0, 12, 12, 12, 12, 12, 12, 12, 12, 12});

        THEN("they are divided over the following points")
        {
            CHECK(FetchSteps("a") == Steps {0, 0, 2, 2, 2, 2, 2, 2, 0, 0, 0});
        }
    }

    WHEN("they can't be divided evenly")
    {
        AddTrackWithSteps(kPath, {16, 16, 16, 16, 16, 16, 16});

        THEN("the difference is at most one, and all are included")
        {
            CHECK(FetchSteps("a") == Steps {2, 2, 3, 3, 3, 3, 0});
        }
    }

    WHEN("there are new steps before the old ones have been sent")
    {
        AddTrackWithSteps(kPath, {12, 12, 12, 20, 20, 20, 20, 20, 20, 20});

        THEN("the rest is divided together with them")
        {
            CHECK(FetchSteps("a") == Steps {2, 2, 2, 2, 2, 2, 2, 3, 3, 0});
        }
    }

    WHEN("the track ends before they have been sent")
    {
        AddTrackWithSteps(kPath, {12, 12, 12});

        THEN("the last point has the rest")
        {
            CHECK(FetchSteps("a") == Steps {2, 2, 8});
        }
    }

    WHEN("the track has a single point")
    {
        AddTrackWithSteps(kPath, {5});

        THEN("it has all of them")
        {
            CHECK(FetchSteps("a") == Steps {5});
        }
    }

    WHEN("it's a longer run, with steps every 6.4 seconds")
    {
        Steps totals;
        for (auto second = 0; second < 300; second++)
        {
            totals.push_back(second * 10 / 64 * 17);
        }
        AddTrackWithSteps(kPath, totals);

        THEN("the sum is the total steps, without any large differences")
        {
            const auto steps = FetchSteps("a");

            REQUIRE(steps.size() == totals.size());
            CHECK(std::accumulate(steps.begin(), steps.end(), 0u) == totals.back());
            // The last one might have more
            CHECK(*std::max_element(steps.begin(), steps.end() - 1) <= 4);
        }
    }

    WHEN("the total decreases, which it shouldn't")
    {
        AddTrackWithSteps(kPath, {6, 6, 6, 6, 6, 6, 3, 3});

        THEN("there are no negative steps")
        {
            CHECK(FetchSteps("a") == Steps {1, 1, 1, 1, 1, 1, 0, 0});
        }
    }
}

TEST_CASE_FIXTURE(TracksFixture, "unreadable tracks don't stop the sync")
{
    mock_filesystem::SetFile("tracks/20261226a.trk", "not a track");

    // Without points, Gadgetbridge just continues with the next track
    CHECK(Fetch("20261226a") == kHeader);
    // E.g., removed since it was listed
    CHECK(Fetch("20261226b") == kHeader);
}

TEST_CASE_FIXTURE(TracksFixture, "sending a track is stopped")
{
    AddTrack("tracks/20261225a.trk", 100);
    AddTrack("tracks/20261226a.trk", 100);

    GIVEN("a track is being sent")
    {
        Receive(R"({"t":"fetchRec","id":"20261225a","last":"false"})");
        AdvanceTimeAndRunLoop(2 * kInterval);
        REQUIRE(TakeMessages().size() == 3);

        WHEN("Gadgetbridge stops it")
        {
            Receive(R"({"t":"fetchRec","id":"stop"})");
            AdvanceTimeAndRunLoop(10s);

            THEN("nothing more is sent")
            {
                CHECK(TakeText().empty());
            }
        }

        WHEN("the request has no id")
        {
            Receive(R"({"t":"fetchRec"})");
            AdvanceTimeAndRunLoop(10s);

            THEN("nothing more is sent")
            {
                CHECK(TakeText().empty());
            }
        }

        WHEN("the phone disconnects")
        {
            state.Set<AS::bluetooth::connected>(false);
            AdvanceTimeAndRunLoop(10s);

            THEN("nothing more is sent")
            {
                CHECK(TakeText().empty());
            }

            AND_WHEN("it connects again")
            {
                state.Set<AS::bluetooth::connected>(true);
                AdvanceTimeAndRunLoop(20s);
                TakeText();

                THEN("the track isn't continued, but can be fetched from the start")
                {
                    const auto csv = Fetch("20261225a");

                    CHECK(std::ranges::count(csv, '\n') == 101);
                }
            }
        }

        WHEN("another one is fetched")
        {
            const auto csv = Fetch("20261226a");

            THEN("only that one is sent")
            {
                CHECK(std::ranges::count(csv, '\n') == 101);

                AdvanceTimeAndRunLoop(10s);
                CHECK(TakeText().empty());
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "without recorded tracks, nothing is listed")
{
    ble_pool.Start("ble");
    state.Set<AS::bluetooth::connected>(true);
    RunLoopWhileReady();

    auto& notified = srv.notified[hal::detail::StringToUuid128(kTxCharacteristicUuid)[0]];
    notified.clear();

    srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"listRecs\",\"id\":\"19700101a\"})\n");
    RunLoopWhileReady();
    CHECK(notified == "{\"t\":\"actTrksList\",\"list\":[]}\r\n");

    notified.clear();
    srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"fetchRec\",\"id\":\"20261226a\"})\n");
    AdvanceTimeAndRunLoop(1s);
    CHECK(notified.ends_with("{\"t\":\"actTrk\",\"log\":\"20261226a\",\"cnt\":2}\r\n"));
}

TEST_SUITE_END();
