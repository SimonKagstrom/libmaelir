// The in-memory filesystem used by the other unit tests
#include "mock_filesystem.hh"

#include <doctest/doctest.h>

namespace
{

class Fixture
{
public:
    Fixture()
    {
        mock_filesystem::Clear();
    }

    ~Fixture()
    {
        mock_filesystem::Clear();
    }

    Filesystem filesystem {"/sdcard"};
};

} // namespace

TEST_SUITE_BEGIN("filesystem");

#include "filesystem_tests.hh"

TEST_CASE_FIXTURE(Fixture, "the mock filesystem can be full")
{
    mock_filesystem::SetCapacity(10);
    CHECK(filesystem.FreeSpace() == 10);

    REQUIRE(filesystem.WriteFile("a.txt", Bytes("1234567")));
    CHECK(filesystem.FreeSpace() == 3);

    WHEN("something too large is written")
    {
        CHECK_FALSE(filesystem.WriteFile("b.txt", Bytes("1234")));

        THEN("it's not stored")
        {
            CHECK(filesystem.FreeSpace() == 3);
            CHECK(Contents(filesystem, "b.txt") == "");
        }
    }

    WHEN("exactly the rest is written")
    {
        CHECK(filesystem.WriteFile("b.txt", Bytes("123")));
        CHECK(filesystem.FreeSpace() == 0);

        THEN("removing a file makes room again")
        {
            CHECK(filesystem.Remove("a.txt"));
            CHECK(filesystem.FreeSpace() == 7);
            CHECK(filesystem.WriteFile("c.txt", Bytes("1234")));
        }
    }
}

TEST_SUITE_END();
