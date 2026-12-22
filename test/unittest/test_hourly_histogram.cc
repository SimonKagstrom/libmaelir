#include "hourly_histogram.hh"
#include "mock_time.hh"
#include "test.hh"

#include <numeric>

namespace
{

// 2025-12-12 00:00, local time
constexpr uint32_t kMidnight = 1765497600;

constexpr uint32_t
LocalTime(uint32_t hour, uint32_t minute = 0, uint32_t second = 0)
{
    return kMidnight + hour * 60 * 60 + minute * 60 + second;
}

class Fixture : public TimeFixture
{
public:
    // One at a time, like the wakeups
    void Wake(uint32_t count = 1)
    {
        for (auto i = 0u; i < count; i++)
        {
            histogram.Add();
        }
    }

    uint32_t Total()
    {
        const auto day = histogram.Read();

        return std::accumulate(day.counts.begin(), day.counts.end(), 0u);
    }

    HourlyHistogram histogram;
};

} // namespace

TEST_SUITE_BEGIN("hourly_histogram");

TEST_CASE_FIXTURE(Fixture, "nothing is recorded before it's enabled")
{
    Wake(10);
    AdvanceTime(25h);
    Wake(10);

    const auto day = histogram.Read();
    CHECK(Total() == 0);
    CHECK_FALSE(day.complete);
}

TEST_CASE_FIXTURE(Fixture, "the wakeups are counted per local hour, from the next whole hour")
{
    histogram.Enable(LocalTime(13, 59, 50));

    WHEN("it wakes up before the next whole hour")
    {
        AdvanceTime(9999ms);
        Wake();

        THEN("it's not counted")
        {
            CHECK(Total() == 0);
        }
    }

    WHEN("it wakes up in the following hours")
    {
        AdvanceTime(10s);
        Wake(3);
        AdvanceTime(1h - 1ms);
        Wake(2);
        AdvanceTime(1ms);
        Wake();

        THEN("the wakeups are counted in the local hours")
        {
            const auto day = histogram.Read();

            CHECK(day.counts[14] == 5);
            CHECK(day.counts[15] == 1);
            CHECK(Total() == 6);
            CHECK_FALSE(day.complete);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "a complete day is read while the next is collected")
{
    histogram.Enable(LocalTime(13, 30));
    AdvanceTime(30min);

    // Hour h of the day gets h + 1 wakeups, i.e., 14:00 gets 15 and 13:00 (the last) 14
    for (auto i = 0u; i < IHourlyHistogram::kHours; i++)
    {
        const auto hour = (14 + i) % IHourlyHistogram::kHours;

        Wake(hour + 1);
        AdvanceTime(1h);
    }

    THEN("the first day is still being collected")
    {
        const auto day = histogram.Read();

        CHECK_FALSE(day.complete);
        CHECK(day.counts[14] == 15);
        CHECK(day.counts[13] == 14);
    }

    WHEN("it wakes up the next day")
    {
        Wake();

        THEN("the first day is read, without the new wakeup")
        {
            const auto day = histogram.Read();

            CHECK(day.complete);
            for (auto hour = 0u; hour < IHourlyHistogram::kHours; hour++)
            {
                CHECK(day.counts[hour] == hour + 1);
            }
        }

        AND_WHEN("another day passes, with wakeups only at 14:00")
        {
            AdvanceTime(24h);
            Wake();

            THEN("the second day is read, and the hours without wakeups are zero")
            {
                const auto day = histogram.Read();

                CHECK(day.complete);
                CHECK(day.counts[14] == 1);
                CHECK(Total() == 1);
            }
        }
    }

    WHEN("it next wakes up later the next day")
    {
        // 20:00
        AdvanceTime(6h);
        Wake();

        THEN("the first day is read")
        {
            CHECK(histogram.Read().complete);
            CHECK(Total() == 300);
        }

        AND_WHEN("the second day is complete")
        {
            // 14:00 the day after
            AdvanceTime(18h);
            Wake(2);

            THEN("it's read, with the wakeup at 20:00")
            {
                CHECK(histogram.Read().counts[20] == 1);
                CHECK(Total() == 1);
            }
        }
    }

    WHEN("it doesn't wake up again for more than a day")
    {
        // 20:00 the day after
        AdvanceTime(30h);
        Wake();

        THEN("the last complete day, without wakeups, is read")
        {
            CHECK(histogram.Read().complete);
            CHECK(Total() == 0);
        }

        AND_WHEN("the day being collected is complete")
        {
            // 14:00 the day after
            AdvanceTime(18h);
            Wake(2);

            THEN("it's read")
            {
                CHECK(histogram.Read().counts[20] == 1);
                CHECK(Total() == 1);
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "enabling it again starts over")
{
    histogram.Enable(LocalTime(10, 59, 59));
    AdvanceTime(1s);
    Wake(5);
    AdvanceTime(25h);
    Wake();
    REQUIRE(histogram.Read().complete);

    histogram.Enable(LocalTime(20, 0));
    Wake();

    const auto day = histogram.Read();
    CHECK_FALSE(day.complete);
    CHECK(Total() == 0);

    AdvanceTime(1h);
    Wake();
    CHECK(histogram.Read().counts[21] == 1);
}

TEST_CASE_FIXTURE(Fixture, "amounts are added to the current hour")
{
    histogram.Enable(LocalTime(8, 0));
    AdvanceTime(1h);

    histogram.Add(120);
    histogram.Add(3);
    AdvanceTime(1h);
    histogram.Add(0);
    histogram.Add(3600);

    const auto day = histogram.Read();
    CHECK(day.counts[9] == 123);
    CHECK(day.counts[10] == 3600);
    CHECK(Total() == 3723);
}

TEST_SUITE_END();
