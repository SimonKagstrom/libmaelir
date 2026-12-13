#include "calendar.hh"
#include "test.hh"

TEST_SUITE_BEGIN("calendar");

namespace
{

// 2026-10-24 00:00:00 UTC
constexpr uint32_t kMidnight = 1792800000;
constexpr uint32_t kHour = 60 * 60;
constexpr uint32_t kDay = 24 * kHour;

CalendarEvent
Event(uint32_t start, uint32_t duration, std::string title = "Event")
{
    return {.title = std::move(title), .start = start, .duration = duration, .color = 0};
}

// The title of the next event today, or "" if none
std::string
NextToday(const Calendar& calendar, uint32_t utc, int16_t timezone_minutes = 0)
{
    auto event = calendar.NextToday(utc, timezone_minutes);

    return event ? event->title : "";
}

} // namespace

TEST_CASE("events covering whole local days are all-day")
{
    CHECK(Event(kMidnight, kDay).IsAllDay(0));
    CHECK(Event(kMidnight, 3 * kDay).IsAllDay(0));

    // Ending at 23:59 (or 23:59:59)
    CHECK(Event(kMidnight, kDay - 60).IsAllDay(0));
    CHECK(Event(kMidnight, kDay - 1).IsAllDay(0));
    CHECK(Event(kMidnight, 2 * kDay - 60).IsAllDay(0));

    // Local midnight east and west of UTC
    CHECK(Event(kMidnight - 2 * kHour, kDay).IsAllDay(120));
    CHECK(Event(kMidnight + 5 * kHour, kDay).IsAllDay(-300));
    CHECK(Event(kMidnight - 5 * kHour - 30 * 60, kDay).IsAllDay(330));
}

TEST_CASE("other events are not all-day")
{
    // UTC midnight, but not local midnight
    CHECK_FALSE(Event(kMidnight, kDay).IsAllDay(60));
    CHECK_FALSE(Event(kMidnight, kDay).IsAllDay(-60));

    // Not whole days
    CHECK_FALSE(Event(kMidnight, 0).IsAllDay(0));
    CHECK_FALSE(Event(kMidnight, 60).IsAllDay(0));
    CHECK_FALSE(Event(kMidnight, kDay - 61).IsAllDay(0));
    CHECK_FALSE(Event(kMidnight, kDay + kHour).IsAllDay(0));
    CHECK_FALSE(Event(kMidnight, 2 * kDay - 61).IsAllDay(0));

    // A day long, but not from midnight
    CHECK_FALSE(Event(kMidnight + kHour, kDay).IsAllDay(0));
}

TEST_CASE("events are ongoing from the start until the end")
{
    const auto event = Event(kMidnight + 9 * kHour, kHour);

    CHECK_FALSE(event.IsOngoing(kMidnight + 9 * kHour - 1));
    CHECK(event.IsOngoing(kMidnight + 9 * kHour));
    CHECK(event.IsOngoing(kMidnight + 10 * kHour - 1));
    CHECK_FALSE(event.IsOngoing(kMidnight + 10 * kHour));

    // Without overflow at the end of time
    CHECK(Event(0xffffff00, 0x200).IsOngoing(0xffffffff));
}

TEST_CASE("the next event today is the ongoing or upcoming one")
{
    const auto calendar = Calendar {
        .events =
            {
                Event(kMidnight, kDay, "All day"),
                Event(kMidnight + 9 * kHour, kHour, "Morning"),
                Event(kMidnight + 12 * kHour, kHour, "Lunch"),
                Event(kMidnight + kDay + 9 * kHour, kHour, "Tomorrow"),
            },
        .updated = kMidnight,
    };

    // All-day events are left out
    CHECK(NextToday(calendar, kMidnight + 8 * kHour) == "Morning");
    CHECK(NextToday(calendar, kMidnight + 9 * kHour + 30 * 60) == "Morning");
    CHECK(NextToday(calendar, kMidnight + 10 * kHour) == "Lunch");

    // Nothing more today
    CHECK(NextToday(calendar, kMidnight + 13 * kHour) == "");
    CHECK(NextToday(calendar, kMidnight + 23 * kHour) == "");

    // The next day
    CHECK(NextToday(calendar, kMidnight + kDay) == "Tomorrow");

    // Nothing at all
    CHECK(NextToday(Calendar {}, kMidnight) == "");
    CHECK(NextToday(Calendar {.events = {Event(kMidnight, kDay)}, .updated = 1}, kMidnight) == "");
}

TEST_CASE("the next event today is by the local day")
{
    // 23:00 UTC, i.e., 01:00 the next day at UTC+2
    const auto calendar = Calendar {
        .events = {Event(kMidnight + 23 * kHour, kHour, "Late")},
        .updated = kMidnight,
    };

    CHECK(NextToday(calendar, kMidnight + 20 * kHour, 0) == "Late");
    CHECK(NextToday(calendar, kMidnight + 20 * kHour, 120) == "");
    // After local midnight
    CHECK(NextToday(calendar, kMidnight + 22 * kHour, 120) == "Late");

    // Started yesterday, and still ongoing
    const auto overnight = Calendar {
        .events = {Event(kMidnight - 2 * kHour, 4 * kHour, "Overnight")},
        .updated = kMidnight,
    };
    CHECK(NextToday(overnight, kMidnight + kHour) == "Overnight");
}

TEST_SUITE_END();
