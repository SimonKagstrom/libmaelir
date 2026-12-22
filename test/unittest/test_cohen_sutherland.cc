#include "cohen_sutherland.hh"
#include "test.hh"

#include <random>

namespace
{

constexpr auto kBounds = hal::DisplayExtents {400, 320};

struct Line
{
    int32_t x0;
    int32_t y0;
    int32_t x1;
    int32_t y1;

    bool operator==(const Line& other) const = default;
};

bool
Clip(Line& line)
{
    return cs::ClipLine(kBounds, line.x0, line.y0, line.x1, line.y1);
}

} // namespace

TEST_SUITE_BEGIN("cohen_sutherland");

TEST_CASE("points on the edges are inside")
{
    CHECK(cs::PointInside(kBounds, 0, 0));
    CHECK(cs::PointInside(kBounds, 399, 319));

    CHECK_FALSE(cs::PointInside(kBounds, 400, 0));
    CHECK_FALSE(cs::PointInside(kBounds, 0, 320));
    CHECK_FALSE(cs::PointInside(kBounds, -1, 0));
    CHECK_FALSE(cs::PointInside(kBounds, 0, -1));
}

TEST_CASE("a line inside is kept as it is")
{
    auto line = Line {0, 0, 399, 319};

    REQUIRE(Clip(line));
    CHECK(line == Line {0, 0, 399, 319});
}

TEST_CASE("a line outside is rejected")
{
    auto right = Line {400, 0, 500, 319};
    auto below = Line {0, 320, 399, 400};
    auto above_left = Line {-10, -10, -1, -5};

    CHECK_FALSE(Clip(right));
    CHECK_FALSE(Clip(below));
    CHECK_FALSE(Clip(above_left));
}

TEST_CASE("a line through the bounds is clipped to the last pixels")
{
    SUBCASE("horizontal")
    {
        auto line = Line {-100, 10, 1000, 10};

        REQUIRE(Clip(line));
        CHECK(line == Line {0, 10, 399, 10});
    }

    SUBCASE("vertical")
    {
        auto line = Line {20, 1000, 20, -100};

        REQUIRE(Clip(line));
        CHECK(line == Line {20, 319, 20, 0});
    }

    SUBCASE("diagonal")
    {
        auto line = Line {-10, -10, 1000, 1000};

        REQUIRE(Clip(line));
        CHECK(line == Line {0, 0, 319, 319});
    }
}

TEST_CASE("clipped end points are always inside")
{
    std::mt19937 rng(4711);
    std::uniform_int_distribution<int32_t> dist(-1000, 1000);

    for (auto i = 0; i < 1000; i++)
    {
        auto line = Line {dist(rng), dist(rng), dist(rng), dist(rng)};

        if (Clip(line))
        {
            REQUIRE(cs::PointInside(kBounds, line.x0, line.y0));
            REQUIRE(cs::PointInside(kBounds, line.x1, line.y1));
        }
    }
}

TEST_SUITE_END();
