#include "gadget_bridge_fixture.hh"
#include "json_writer.hh"

namespace
{

// Sent on the first connect, after the weather request, with nothing stored yet
constexpr auto kCalendarSyncRequest = "{\"t\":\"force_calendar_sync\",\"ids\":[]}\r\n";

// Calendar colours as Java ints (Google Calendar "Tomato" and "Peacock")
constexpr int64_t kTomato = static_cast<int32_t>(0xffd50000);
constexpr int64_t kPeacock = static_cast<int32_t>(0xff039be5);

constexpr uint8_t kRed = 0b100;
constexpr uint8_t kCyan = 0b011;
constexpr uint8_t kBlue = 0b001;

constexpr uint32_t kHour = 60 * 60;

// A calendar event, like BangleJSDeviceSupport.onAddCalendarEvent
std::string
CalendarEventLine(
    int64_t id, uint32_t start, uint32_t duration, bool all_day = false, int64_t color = kTomato)
{
    return "\x10GB(" +
           JsonWriter()
               .Add("t", "calendar")
               .Add("id", id)
               .Add("type", 0)
               .Add("timestamp", start)
               .Add("durationInSeconds", duration)
               .Add("title", "Event " + std::to_string(id))
               .Add("description", "Bring the papers")
               .Add("location", "Kungsgatan 3")
               .Add("calName", "Personal")
               .Add("color", color)
               .Add("allDay", all_day)
               .ToString() +
           ")\n";
}

// The titles of the published events, in order
std::vector<std::string>
Titles(const Calendar& calendar)
{
    std::vector<std::string> out;
    for (const auto& event : calendar.events)
    {
        out.push_back(event.title);
    }

    return out;
}

} // namespace

TEST_SUITE_BEGIN("gadget_bridge_calendar");

TEST_CASE("calendar colours are simplified to the nearest hue")
{
    // The six themselves
    CHECK(gadget_bridge::ArgbToCalendarColor(0xffff0000) == 0b100);
    CHECK(gadget_bridge::ArgbToCalendarColor(0xff00ff00) == 0b010);
    CHECK(gadget_bridge::ArgbToCalendarColor(0xff0000ff) == 0b001);
    CHECK(gadget_bridge::ArgbToCalendarColor(0xffffff00) == 0b110);
    CHECK(gadget_bridge::ArgbToCalendarColor(0xff00ffff) == 0b011);
    CHECK(gadget_bridge::ArgbToCalendarColor(0xffff00ff) == 0b101);

    // Google Calendar colours: Tomato, Basil, Peacock, Grape, Banana
    CHECK(gadget_bridge::ArgbToCalendarColor(0xffd50000) == 0b100);
    CHECK(gadget_bridge::ArgbToCalendarColor(0xff0b8043) == 0b010);
    CHECK(gadget_bridge::ArgbToCalendarColor(0xff039be5) == 0b011);
    CHECK(gadget_bridge::ArgbToCalendarColor(0xff8e24aa) == 0b101);
    CHECK(gadget_bridge::ArgbToCalendarColor(0xfff6bf26) == 0b110);

    // Orange is just past the middle, between red and yellow
    CHECK(gadget_bridge::ArgbToCalendarColor(0xffff7f00) == 0b100);
    CHECK(gadget_bridge::ArgbToCalendarColor(0xffff8000) == 0b110);

    // Dark and pale colours keep their hue, rather than becoming black or white
    CHECK(gadget_bridge::ArgbToCalendarColor(0xff200000) == 0b100);
    CHECK(gadget_bridge::ArgbToCalendarColor(0xffffe0e0) == 0b100);
    CHECK(gadget_bridge::ArgbToCalendarColor(0xffe0e0ff) == 0b001);

    // The alpha is ignored
    CHECK(gadget_bridge::ArgbToCalendarColor(0x00ff0000) == 0b100);

    // Greys have no hue
    for (auto grey : {0xff000000u, 0xffffffffu, 0xff616161u, 0u})
    {
        CAPTURE(grey);
        CHECK(gadget_bridge::ArgbToCalendarColor(grey) == kBlue);
    }
}

TEST_CASE_FIXTURE(Fixture, "calendar events from Gadgetbridge are published")
{
    // 2025-12-06 05:46:40 UTC
    constexpr uint32_t kNow = 1765000000;

    ble_pool.Start("ble");
    state.Set<AS::clock>(kNow);
    state.Set<AS::timezone>(60);
    DoRunLoop();

    REQUIRE(state.Get<AS::calendar>()->events.empty());
    REQUIRE(state.Get<AS::calendar>()->updated == 0);

    WHEN("events arrive, out of order")
    {
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(3, kNow + 3 * kHour, kHour));
        srv.Inject(kRxCharacteristicUuid,
                   CalendarEventLine(1, kNow + kHour, kHour / 2, false, kPeacock));
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(2, kNow + 2 * kHour, kHour));
        DoRunLoop();

        THEN("they are published by start")
        {
            auto calendar = state.Get<AS::calendar>();
            CHECK(calendar->updated == kNow);
            REQUIRE(Titles(*calendar) ==
                    std::vector<std::string> {"Event 1", "Event 2", "Event 3"});

            CHECK(calendar->events[0].start == kNow + kHour);
            CHECK(calendar->events[0].duration == kHour / 2);
            CHECK(calendar->events[0].color == kCyan);
            CHECK(calendar->events[1].color == kRed);
            CHECK_FALSE(calendar->events[0].IsAllDay(60));
        }

        AND_WHEN("an event is changed")
        {
            srv.Inject(kRxCharacteristicUuid, CalendarEventLine(1, kNow + 4 * kHour, kHour));
            DoRunLoop();

            THEN("it's replaced")
            {
                auto calendar = state.Get<AS::calendar>();
                REQUIRE(Titles(*calendar) ==
                        std::vector<std::string> {"Event 2", "Event 3", "Event 1"});
                CHECK(calendar->events[2].start == kNow + 4 * kHour);
                CHECK(calendar->events[2].color == kRed);
            }
        }

        AND_WHEN("an event is removed")
        {
            srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"calendar-\",\"id\":2})\n");
            DoRunLoop();

            THEN("it's no longer published")
            {
                CHECK(Titles(*state.Get<AS::calendar>()) ==
                      std::vector<std::string> {"Event 1", "Event 3"});
            }
        }

        AND_WHEN("several events, and an unknown one, are removed at once")
        {
            srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"calendar-\",\"id\":[1,3,17]})\n");
            DoRunLoop();

            THEN("they are no longer published")
            {
                CHECK(Titles(*state.Get<AS::calendar>()) == std::vector<std::string> {"Event 2"});
            }
        }

        AND_WHEN("time passes the end of the first event")
        {
            // As the clock handler, at the minute boundary
            state.Set<AS::clock>(kNow + kHour + kHour / 2);
            AdvanceTimeAndRunLoop(seconds(kHour + kHour / 2));
            auto before = Titles(*state.Get<AS::calendar>());

            AdvanceTimeAndRunLoop(GadgetBridgeCalendar::kEndMargin);

            THEN("it's removed after the margin, but not before")
            {
                CHECK(before == std::vector<std::string> {"Event 1", "Event 2", "Event 3"});

                auto calendar = state.Get<AS::calendar>();
                CHECK(Titles(*calendar) == std::vector<std::string> {"Event 2", "Event 3"});
                CHECK(calendar->updated == kNow);
            }
        }

        AND_WHEN("the clock is late when the first event ends")
        {
            state.Set<AS::clock>(kNow + kHour + kHour / 2 - 60);
            AdvanceTimeAndRunLoop(seconds(kHour + kHour / 2) +
                                  GadgetBridgeCalendar::kEndMargin);
            auto before = Titles(*state.Get<AS::calendar>());

            // The timer is restarted, for what's left according to the clock
            state.Set<AS::clock>(kNow + kHour + kHour / 2);
            AdvanceTimeAndRunLoop(60s + GadgetBridgeCalendar::kEndMargin);

            THEN("it's removed when the clock has passed it")
            {
                CHECK(before == std::vector<std::string> {"Event 1", "Event 2", "Event 3"});
                CHECK(Titles(*state.Get<AS::calendar>()) ==
                      std::vector<std::string> {"Event 2", "Event 3"});
            }
        }

        AND_WHEN("only the clock changes")
        {
            state.Set<AS::clock>(kNow + 10 * kHour);
            DoRunLoop();

            THEN("nothing is removed until the next end")
            {
                CHECK(state.Get<AS::calendar>()->events.size() == 3);
            }
        }
    }

    WHEN("an event ending in more than a day arrives")
    {
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(1, kNow - kHour, 3 * 24 * kHour));
        DoRunLoop();

        AND_WHEN("time passes its end")
        {
            state.Set<AS::clock>(kNow + 2 * 24 * kHour - kHour - 60);
            AdvanceTimeAndRunLoop(seconds(2 * 24 * kHour - kHour - 60));
            auto before = Titles(*state.Get<AS::calendar>());

            state.Set<AS::clock>(kNow + 3 * 24 * kHour - kHour);
            AdvanceTimeAndRunLoop(seconds(24 * kHour + 60) +
                                  GadgetBridgeCalendar::kEndMargin);

            THEN("it's removed then, but not before")
            {
                CHECK(before == std::vector<std::string> {"Event 1"});
                CHECK(state.Get<AS::calendar>()->events.empty());
            }
        }
    }

    WHEN("an ended and an ongoing event arrive")
    {
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(1, kNow - 2 * kHour, kHour));
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(2, kNow - kHour, 2 * kHour));
        DoRunLoop();

        THEN("only the ongoing one is published")
        {
            CHECK(Titles(*state.Get<AS::calendar>()) == std::vector<std::string> {"Event 2"});
        }
    }

    WHEN("broken events arrive")
    {
        for (const auto& line : {
                 "{\"t\":\"calendar\",\"timestamp\":1765003600}",
                 "{\"t\":\"calendar\",\"id\":1}",
                 "{\"t\":\"calendar\",\"id\":2,\"timestamp\":\"1765003600\"}",
                 "{\"t\":\"calendar\",\"id\":3,\"timestamp\":-1}",
                 "{\"t\":\"calendar\",\"id\":\"4\",\"timestamp\":1765003600}",
                 "{\"t\":\"calendar-\"}",
                 "{\"t\":\"calendar-\",\"id\":\"4\"}",
             })
        {
            srv.Inject(kRxCharacteristicUuid, std::string("\x10GB(") + line + ")\n");
        }
        DoRunLoop();

        THEN("they are ignored")
        {
            CHECK(state.Get<AS::calendar>()->events.empty());
            CHECK(state.Get<AS::calendar>()->updated == 0);
        }
    }

    WHEN("an event with only an id and start arrives")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"calendar\",\"id\":5,\"timestamp\":1765003600,"
                   "\"durationInSeconds\":-1,\"color\":\"red\",\"allDay\":1})\n");
        DoRunLoop();

        THEN("the rest is empty")
        {
            auto calendar = state.Get<AS::calendar>();
            REQUIRE(calendar->events.size() == 1);
            CHECK(calendar->events[0].title == "");
            CHECK(calendar->events[0].start == 1765003600);
            CHECK(calendar->events[0].duration == 0);
            CHECK(calendar->events[0].color == kBlue);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "all-day calendar events start at local midnight")
{
    // 2025-12-06 05:46:40 UTC, and the UTC midnights around it
    constexpr uint32_t kNow = 1765000000;
    constexpr uint32_t kToday = 1764979200;
    constexpr uint32_t kTomorrow = kToday + 24 * kHour;

    ble_pool.Start("ble");
    state.Set<AS::clock>(kNow);
    state.Set<AS::timezone>(60);
    DoRunLoop();

    WHEN("all-day events for today and tomorrow arrive, as UTC midnight")
    {
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(2, kTomorrow, 24 * kHour, true));
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(1, kToday, 24 * kHour, true));
        // At UTC midnight, but not all-day
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(3, kTomorrow, kHour));
        DoRunLoop();

        THEN("they are moved to local midnight")
        {
            auto calendar = state.Get<AS::calendar>();
            REQUIRE(Titles(*calendar) ==
                    std::vector<std::string> {"Event 1", "Event 2", "Event 3"});
            CHECK(calendar->events[0].start == kToday - kHour);
            CHECK(calendar->events[1].start == kTomorrow - kHour);
            CHECK(calendar->events[2].start == kTomorrow);

            CHECK(calendar->events[0].IsAllDay(60));
            CHECK(calendar->events[1].IsAllDay(60));
            CHECK_FALSE(calendar->events[2].IsAllDay(60));
        }

        AND_WHEN("the timezone changes")
        {
            state.Set<AS::timezone>(120);
            DoRunLoop();

            THEN("they are moved to the new local midnight")
            {
                auto calendar = state.Get<AS::calendar>();
                REQUIRE(calendar->events.size() == 3);
                CHECK(calendar->events[0].start == kToday - 2 * kHour);
                CHECK(calendar->events[1].start == kTomorrow - 2 * kHour);
                CHECK(calendar->events[2].start == kTomorrow);
                CHECK(calendar->events[1].IsAllDay(120));
            }
        }

        AND_WHEN("time passes local midnight")
        {
            state.Set<AS::clock>(kTomorrow - kHour);
            AdvanceTimeAndRunLoop(seconds(kTomorrow - kHour - kNow) +
                                  GadgetBridgeCalendar::kEndMargin);

            THEN("today's event has ended")
            {
                CHECK(Titles(*state.Get<AS::calendar>()) ==
                      std::vector<std::string> {"Event 2", "Event 3"});
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the earliest calendar events are kept and published")
{
    constexpr uint32_t kNow = 1765000000;
    constexpr auto kStored = GadgetBridgeCalendar::kStoredEvents;
    constexpr auto kPublished = GadgetBridgeCalendar::kPublishedEvents;
    // More than can be stored. Event i starts after i + 1 hours
    constexpr auto kEvents = static_cast<int64_t>(kStored + 5);

    ble_pool.Start("ble");
    state.Set<AS::clock>(kNow);
    DoRunLoop();

    auto inject = [this](int64_t id) {
        srv.Inject(kRxCharacteristicUuid,
                   CalendarEventLine(id, kNow + (id + 1) * kHour, kHour / 2));
        DoRunLoop();
    };
    auto expected = [](int64_t first, int64_t count) {
        std::vector<std::string> out;
        for (auto id = first; id < first + count; id++)
        {
            out.push_back("Event " + std::to_string(id));
        }
        return out;
    };

    WHEN("events arrive, the latest first")
    {
        for (auto id = kEvents - 1; id >= 0; id--)
        {
            inject(id);
        }

        THEN("the first ones are published")
        {
            CHECK(Titles(*state.Get<AS::calendar>()) == expected(0, kPublished));
        }

        AND_WHEN("all but the last two stored have ended")
        {
            state.Set<AS::clock>(kNow + (kStored - 2) * kHour + kHour / 2);
            AdvanceTimeAndRunLoop(seconds((kStored - 2) * kHour + kHour / 2) +
                                  GadgetBridgeCalendar::kEndMargin);

            THEN("those are published, but not the dropped later ones")
            {
                CHECK(Titles(*state.Get<AS::calendar>()) == expected(kStored - 2, 2));
            }
        }
    }

    WHEN("events arrive, the earliest first")
    {
        for (auto id = 0; id < kEvents; id++)
        {
            inject(id);
        }

        THEN("the first ones are published")
        {
            CHECK(Titles(*state.Get<AS::calendar>()) == expected(0, kPublished));
        }

        AND_WHEN("all but the last two stored have ended")
        {
            state.Set<AS::clock>(kNow + (kStored - 2) * kHour + kHour / 2);
            AdvanceTimeAndRunLoop(seconds((kStored - 2) * kHour + kHour / 2) +
                                  GadgetBridgeCalendar::kEndMargin);

            THEN("those are published, but not the dropped later ones")
            {
                CHECK(Titles(*state.Get<AS::calendar>()) == expected(kStored - 2, 2));
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the calendar is synced with Gadgetbridge when events are missing")
{
    constexpr uint32_t kNow = 1765000000;
    constexpr auto kStored = static_cast<int64_t>(GadgetBridgeCalendar::kStoredEvents);

    ble_pool.Start("ble");
    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);
    state.Set<AS::clock>(kNow);
    DoRunLoop();

    // Event i starts after i + 1 hours, and lasts half an hour
    auto inject = [this](int64_t id) {
        srv.Inject(kRxCharacteristicUuid,
                   CalendarEventLine(id, kNow + (id + 1) * kHour, kHour / 2));
        DoRunLoop();
    };
    auto sync_request = [](int64_t first, int64_t count) {
        std::vector<int64_t> ids;
        for (auto id = first; id < first + count; id++)
        {
            ids.push_back(id);
        }
        return JsonWriter().Add("t", "force_calendar_sync").Add("ids", ids).ToString() + "\r\n";
    };
    auto reconnect = [this]() {
        state.Set<AS::bluetooth::connected>(false);
        DoRunLoop();
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();
    };

    WHEN("the phone connects")
    {
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();
        auto directly = srv.notified[tx[0]];
        AdvanceTimeAndRunLoop(GadgetBridgeCalendar::kSyncDelay);

        THEN("a sync is requested after a delay, since nothing is stored after boot")
        {
            CHECK_FALSE(directly.contains("force_calendar_sync"));
            CHECK(srv.notified[tx[0]].ends_with(kCalendarSyncRequest));
        }

        AND_WHEN("it reconnects")
        {
            srv.notified[tx[0]].clear();
            reconnect();
            AdvanceTimeAndRunLoop(GadgetBridgeCalendar::kSyncDelay);

            THEN("no sync is requested again")
            {
                CHECK_FALSE(srv.notified[tx[0]].contains("force_calendar_sync"));
            }
        }

        AND_WHEN("Gadgetbridge asks for a sync")
        {
            inject(0);
            srv.notified[tx[0]].clear();
            srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"force_calendar_sync_start\"})\n");
            DoRunLoop();

            THEN("the stored ids are sent, also when not needed")
            {
                CHECK(srv.notified[tx[0]] == sync_request(0, 1));
            }
        }

        AND_WHEN("more events than can be stored arrive, in order")
        {
            srv.notified[tx[0]].clear();
            for (auto id = 0; id < kStored + 5; id++)
            {
                inject(id);
            }

            THEN("no sync is requested, since there's no room")
            {
                CHECK_FALSE(srv.notified[tx[0]].contains("force_calendar_sync"));
            }

            AND_WHEN("the first event ends")
            {
                srv.notified[tx[0]].clear();
                state.Set<AS::clock>(kNow + kHour + kHour / 2);
                AdvanceTimeAndRunLoop(seconds(kHour + kHour / 2) +
                                      GadgetBridgeCalendar::kEndMargin);

                THEN("a sync is requested, with the stored events")
                {
                    CHECK(srv.notified[tx[0]] == sync_request(1, kStored - 1));
                }

                AND_WHEN("the next event ends")
                {
                    srv.notified[tx[0]].clear();
                    state.Set<AS::clock>(kNow + 2 * kHour + kHour / 2);
                    AdvanceTimeAndRunLoop(seconds(kHour) +
                                          GadgetBridgeCalendar::kEndMargin);

                    THEN("no sync is requested again")
                    {
                        CHECK(srv.notified[tx[0]] == "");
                        CHECK(state.Get<AS::calendar>()->events.front().title == "Event 2");
                    }
                }
            }

            AND_WHEN("the first event ends while disconnected")
            {
                state.Set<AS::bluetooth::connected>(false);
                DoRunLoop();
                srv.notified[tx[0]].clear();

                state.Set<AS::clock>(kNow + kHour + kHour / 2);
                AdvanceTimeAndRunLoop(seconds(kHour + kHour / 2) +
                                      GadgetBridgeCalendar::kEndMargin);
                auto while_disconnected = srv.notified[tx[0]];

                state.Set<AS::bluetooth::connected>(true);
                DoRunLoop();
                AdvanceTimeAndRunLoop(GadgetBridgeCalendar::kSyncDelay);

                THEN("the sync is requested on the next connect")
                {
                    CHECK(while_disconnected == "");
                    CHECK(srv.notified[tx[0]].ends_with(sync_request(1, kStored - 1)));
                }
            }
        }
    }

    WHEN("events are stored before the first connect")
    {
        inject(1);
        inject(0);
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();
        AdvanceTimeAndRunLoop(GadgetBridgeCalendar::kSyncDelay);

        THEN("they are listed in the sync request")
        {
            CHECK(
                srv.notified[tx[0]].ends_with("{\"t\":\"force_calendar_sync\",\"ids\":[1,0]}\r\n"));
        }
    }

    WHEN("the phone disconnects before the sync request")
    {
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();
        state.Set<AS::bluetooth::connected>(false);
        DoRunLoop();
        AdvanceTimeAndRunLoop(GadgetBridgeCalendar::kSyncDelay);
        auto while_disconnected = srv.notified[tx[0]];

        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();
        AdvanceTimeAndRunLoop(GadgetBridgeCalendar::kSyncDelay);

        THEN("it's requested after the next connect")
        {
            CHECK_FALSE(while_disconnected.contains("force_calendar_sync"));
            CHECK(srv.notified[tx[0]].ends_with(kCalendarSyncRequest));
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "calendar events can arrive before the clock is set")
{
    constexpr uint32_t kNow = 1765000000;

    ble_pool.Start("ble");

    WHEN("an event arrives")
    {
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(1, kNow + kHour, kHour));
        DoRunLoop();

        THEN("it's published, and marked as received")
        {
            auto calendar = state.Get<AS::calendar>();
            CHECK(Titles(*calendar) == std::vector<std::string> {"Event 1"});
            CHECK(calendar->updated == 1);
        }

        AND_WHEN("the clock is set to after its end")
        {
            state.Set<AS::clock>(kNow + 3 * kHour);
            DoRunLoop();
            auto before = Titles(*state.Get<AS::calendar>());

            // Checked again each minute until then
            AdvanceTimeAndRunLoop(1min);

            THEN("it's removed within a minute")
            {
                CHECK(before == std::vector<std::string> {"Event 1"});

                auto calendar = state.Get<AS::calendar>();
                CHECK(calendar->events.empty());
                CHECK(calendar->updated == 1);
            }
        }
    }
}

TEST_SUITE_END();
