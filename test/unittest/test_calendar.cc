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
Event(uint32_t start, uint32_t duration)
{
    return {.title = "Event", .start = start, .duration = duration, .color = 0};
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

TEST_SUITE_END();
