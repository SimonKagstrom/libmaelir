#include "test.hh"
#include "weather.hh"

TEST_SUITE_BEGIN("weather");

namespace
{

// 2026-10-24 00:00:00 UTC
constexpr uint32_t kMidnight = 1792800000;
constexpr uint32_t kHour = 60 * 60;
constexpr uint32_t kDay = 24 * kHour;

Weather
SunBetween(uint32_t sunrise, uint32_t sunset)
{
    Weather weather {};

    weather.sunrise = sunrise;
    weather.sunset = sunset;

    return weather;
}

} // namespace

TEST_CASE("it's night outside sunrise to sunset")
{
    const auto weather = SunBetween(kMidnight + 6 * kHour, kMidnight + 16 * kHour);

    CHECK(weather.IsNight(kMidnight));
    CHECK(weather.IsNight(kMidnight + 6 * kHour - 1));
    CHECK_FALSE(weather.IsNight(kMidnight + 6 * kHour));
    CHECK_FALSE(weather.IsNight(kMidnight + 16 * kHour - 1));
    CHECK(weather.IsNight(kMidnight + 16 * kHour));
    CHECK(weather.IsNight(kMidnight + kDay - 1));
}

TEST_CASE("the sunrise and sunset can be from another day")
{
    const auto weather = SunBetween(kMidnight + 6 * kHour, kMidnight + 16 * kHour);

    for (auto midnight : {kMidnight - kDay, kMidnight + kDay, kMidnight + 3 * kDay})
    {
        CHECK(weather.IsNight(midnight + 5 * kHour));
        CHECK_FALSE(weather.IsNight(midnight + 12 * kHour));
        CHECK(weather.IsNight(midnight + 20 * kHour));
    }
}

TEST_CASE("the day can pass midnight UTC")
{
    // E.g., in America
    const auto weather = SunBetween(kMidnight + 14 * kHour, kMidnight + 26 * kHour);

    CHECK_FALSE(weather.IsNight(kMidnight + 1 * kHour));
    CHECK(weather.IsNight(kMidnight + 2 * kHour));
    CHECK(weather.IsNight(kMidnight + 13 * kHour));
    CHECK_FALSE(weather.IsNight(kMidnight + 14 * kHour));
    CHECK_FALSE(weather.IsNight(kMidnight + 23 * kHour));
}

TEST_CASE("it's never night with an unknown or invalid sunrise or sunset")
{
    CHECK_FALSE(SunBetween(0, 0).IsNight(kMidnight));
    CHECK_FALSE(SunBetween(0, kMidnight + 16 * kHour).IsNight(kMidnight));
    CHECK_FALSE(SunBetween(kMidnight + 6 * kHour, 0).IsNight(kMidnight));
    CHECK_FALSE(SunBetween(kMidnight + 16 * kHour, kMidnight + 6 * kHour).IsNight(kMidnight));
}

TEST_SUITE_END();
