#include "test.hh"
#include "time_string.hh"

#include <limits>

TEST_SUITE_BEGIN("time_string");

namespace
{

// 2026-10-24 12:34:56 UTC
constexpr uint32_t kNoon = 1792845296;

} // namespace

TEST_CASE("the clock is shown as local hours and minutes")
{
    CHECK(ClockToString(kNoon, 0) == "12:34");
    CHECK(ClockToString(kNoon, 120) == "14:34");
    CHECK(ClockToString(kNoon, -210) == "09:04");
    CHECK(ClockToString(kNoon, 345) == "18:19");
}

TEST_CASE("the clock wraps around midnight")
{
    // 2026-10-24 23:59:59 UTC
    constexpr uint32_t kBeforeMidnight = 1792886399;

    CHECK(ClockToString(kBeforeMidnight, 0) == "23:59");
    CHECK(ClockToString(kBeforeMidnight + 1, 0) == "00:00");
    CHECK(ClockToString(kBeforeMidnight, 60) == "00:59");
    CHECK(ClockToString(kBeforeMidnight, -12 * 60) == "11:59");
    CHECK(ClockToString(kBeforeMidnight + 1, -60) == "23:00");
}

TEST_CASE("the local time is split into the day and the time of day")
{
    // 2026-10-24 23:59:59 UTC, the last second of day 20750
    constexpr uint32_t kBeforeMidnight = 1792886399;

    CHECK(ToLocalTime(kBeforeMidnight, 0).day == 20750);
    CHECK(ToLocalTime(kBeforeMidnight, 0).second_of_day == 86399);
    CHECK(ToLocalTime(kBeforeMidnight + 1, 0).day == 20751);
    CHECK(ToLocalTime(kBeforeMidnight + 1, 0).second_of_day == 0);

    // The timezone moves the day
    CHECK(ToLocalTime(kBeforeMidnight, 60).day == 20751);
    CHECK(ToLocalTime(kBeforeMidnight, 60).Hour() == 0);
    CHECK(ToLocalTime(kBeforeMidnight + 1, -60).day == 20750);
    CHECK(ToLocalTime(kBeforeMidnight + 1, -60).Hour() == 23);
    CHECK(ToLocalTime(0, -60).day == -1);
}

TEST_CASE("the clock handles the extremes")
{
    CHECK(ClockToString(0, 0) == "00:00");
    CHECK(ClockToString(0, -60) == "23:00");
    CHECK(ClockToString(0, 14 * 60) == "14:00");
    // 2106-02-07 06:28:15 UTC
    CHECK(ClockToString(std::numeric_limits<uint32_t>::max(), 0) == "06:28");
    CHECK(ClockToString(std::numeric_limits<uint32_t>::max(), 14 * 60) == "20:28");
}

TEST_CASE("the date is shown as the local ISO date")
{
    // 2026-10-24 23:59:59 UTC
    constexpr uint32_t kBeforeMidnight = 1792886399;

    CHECK(ClockToIsoDateString(kNoon, 0) == "2026-10-24");
    CHECK(ClockToIsoDateString(kBeforeMidnight, 0) == "2026-10-24");
    CHECK(ClockToIsoDateString(kBeforeMidnight + 1, 0) == "2026-10-25");
    CHECK(ClockToIsoDateString(kBeforeMidnight, 60) == "2026-10-25");
    // 2024-02-29 00:00:00 UTC, leap day
    CHECK(ClockToIsoDateString(1709164800, 0) == "2024-02-29");
    CHECK(ClockToIsoDateString(1709164800, -60) == "2024-02-28");
    // 2025-01-01 00:00:00 UTC, year change backwards
    CHECK(ClockToIsoDateString(1735689600, -1) == "2024-12-31");
}

TEST_CASE("the date handles the extremes")
{
    CHECK(ClockToIsoDateString(0, 0) == "1970-01-01");
    CHECK(ClockToIsoDateString(0, -60) == "1969-12-31");
    CHECK(ClockToIsoDateString(0, -48 * 60) == "1969-12-30");
    CHECK(ClockToIsoDateString(0, 48 * 60) == "1970-01-03");
    CHECK(ClockToIsoDateString(std::numeric_limits<uint32_t>::max(), 0) == "2106-02-07");
    CHECK(ClockToIsoDateString(std::numeric_limits<uint32_t>::max(), 18 * 60) == "2106-02-08");
}

TEST_CASE("the uptime is shown as hours and minutes during the first day")
{
    CHECK(SecondsToUptime(0s) == "00:00");
    CHECK(SecondsToUptime(59s) == "00:00");
    CHECK(SecondsToUptime(60s) == "00:01");
    CHECK(SecondsToUptime(59min + 59s) == "00:59");
    CHECK(SecondsToUptime(1h) == "01:00");
    CHECK(SecondsToUptime(23h + 59min + 59s) == "23:59");
}

TEST_CASE("the uptime is shown as days, hours and minutes after the first day")
{
    CHECK(SecondsToUptime(24h) == "1 day, 00:00");
    CHECK(SecondsToUptime(24h + 59s) == "1 day, 00:00");
    CHECK(SecondsToUptime(24h + 3h + 4min + 5s) == "1 day, 03:04");
    CHECK(SecondsToUptime(48h - 1s) == "1 day, 23:59");
    CHECK(SecondsToUptime(48h) == "2 days, 00:00");
    CHECK(SecondsToUptime(24h * 123 + 12h + 34min) == "123 days, 12:34");
    CHECK(SecondsToUptime(seconds::max()) == "49710 days, 06:28");
}

TEST_SUITE_END();
