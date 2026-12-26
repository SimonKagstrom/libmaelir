#include "mock_filesystem.hh"
#include "track_file.hh"

#include <doctest/doctest.h>
#include <string>
#include <vector>

namespace
{

constexpr auto kPath = "tracks/a.trk";
constexpr auto kHeaderSize = 16uz;

constexpr auto kPoint = TrackPoint {
    .utc = 1798279200,
    .position = {.latitude = 59.3293f, .longitude = 18.0686f},
    .steps = 70000,
    .altitude = 25.5f,
    .hdop = 1.5f,
    .heart_rate = 150,
};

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

    static bool Write(TrackFileWriter& writer, const std::vector<TrackPoint>& points)
    {
        std::vector<TrackRecord> records;
        for (const auto& point : points)
        {
            records.emplace_back(point);
        }

        return writer.Write(records);
    }

    // Open the file, write and close it
    bool Append(const std::vector<TrackPoint>& points)
    {
        auto writer = TrackFileWriter::Open(filesystem, kPath);
        REQUIRE(writer);

        return Write(*writer, points);
    }

    std::vector<TrackPoint> ReadAll()
    {
        auto reader = TrackFileReader::Open(filesystem, kPath);
        REQUIRE(reader);

        std::vector<TrackPoint> out;
        while (const auto point = reader->ReadNext())
        {
            out.push_back(*point);
        }
        // Still at the end
        CHECK_FALSE(reader->ReadNext());

        return out;
    }

    std::string Contents()
    {
        const auto data = filesystem.ReadFile(kPath);
        REQUIRE(data);

        return {reinterpret_cast<const char*>(data->data()), data->size()};
    }

    Filesystem filesystem {"/lfs"};
};

TrackPoint
StoreAndLoad(const TrackPoint& point)
{
    return TrackRecord(point).ToPoint();
}

} // namespace

TEST_SUITE_BEGIN("track_file");

TEST_CASE_FIXTURE(Fixture, "points are written to and read from a track file")
{
    auto later = kPoint;
    later.utc++;
    auto last = kPoint;
    last.utc += 2;

    WHEN("points are written several times while the file is open")
    {
        auto writer = TrackFileWriter::Open(filesystem, kPath);
        REQUIRE(writer);
        REQUIRE(Write(*writer, {kPoint}));
        REQUIRE(Write(*writer, {later, last}));

        THEN("all are read back, in order")
        {
            CHECK(ReadAll() == std::vector {kPoint, later, last});
        }
    }

    WHEN("the file is closed and opened between the writes")
    {
        REQUIRE(Append({kPoint, later}));
        REQUIRE(Append({last}));

        THEN("all are read back, in order")
        {
            CHECK(ReadAll() == std::vector {kPoint, later, last});
        }

        THEN("each uses 20 bytes")
        {
            CHECK(filesystem.OpenReadOnly(kPath)->Size() == kHeaderSize + 3 * 20);
        }
    }

    WHEN("no points are written")
    {
        REQUIRE(Append({}));

        THEN("it's a valid track, without points")
        {
            CHECK(ReadAll().empty());
        }
    }

    WHEN("the file is empty, since writing to it has failed")
    {
        mock_filesystem::SetFile(kPath, "");
        REQUIRE(Append({kPoint}));

        THEN("it can still be used")
        {
            CHECK(ReadAll() == std::vector {kPoint});
        }
    }

    WHEN("the filesystem is full")
    {
        mock_filesystem::SetCapacity(kHeaderSize);

        THEN("writing fails")
        {
            CHECK_FALSE(Append({kPoint}));
        }
    }

    WHEN("there's not even space for the header")
    {
        mock_filesystem::SetCapacity(kHeaderSize - 1);

        THEN("it can't be opened for writing")
        {
            CHECK_FALSE(TrackFileWriter::Open(filesystem, kPath));
        }
    }

    WHEN("the path is a directory")
    {
        mock_filesystem::SetFile(std::string(kPath) + "/file", "");

        THEN("it can't be opened for writing")
        {
            CHECK_FALSE(TrackFileWriter::Open(filesystem, kPath));
        }
    }
}

// Existing tracks must be readable by later versions
TEST_CASE_FIXTURE(Fixture, "the track file format is stable")
{
    REQUIRE(Append({{
        .utc = 0x12345678,
        .position = {.latitude = 1.0f, .longitude = -2.0f},
        .steps = 0x00012345,
        .altitude = 129.0f,
        .hdop = 1.6f,
        .heart_rate = 0x99,
    }}));

    using namespace std::string_literals;
    CHECK(Contents() == "TRCK\x02\0\0\0\0\0\0\0\0\0\0\0"s
                        "\x78\x56\x34\x12"s
                        "\0\0\x80\x3f"s
                        "\0\0\0\xc0"s
                        "\x45\x23\x01\0"s
                        "\x02\x01"s
                        "\x10"s
                        "\x99"s);
}

TEST_CASE_FIXTURE(Fixture, "invalid track files are handled")
{
    REQUIRE(Append({kPoint, kPoint}));
    auto contents = Contents();

    THEN("a missing file can't be opened")
    {
        CHECK_FALSE(TrackFileReader::Open(filesystem, "tracks/b.trk"));
    }

    WHEN("the last point is incomplete")
    {
        contents.pop_back();
        mock_filesystem::SetFile(kPath, contents);

        THEN("the points before it are read")
        {
            CHECK(ReadAll() == std::vector {kPoint});
        }
    }

    WHEN("the header is incomplete")
    {
        mock_filesystem::SetFile(kPath, contents.substr(0, kHeaderSize - 1));

        THEN("it can't be opened")
        {
            CHECK_FALSE(TrackFileReader::Open(filesystem, kPath));
        }
    }

    WHEN("it's something else")
    {
        contents[0] = 'X';
        mock_filesystem::SetFile(kPath, contents);

        THEN("it can't be opened")
        {
            CHECK_FALSE(TrackFileReader::Open(filesystem, kPath));
        }
    }

    THEN("other versions can't be opened")
    {
        for (auto version : {1, 3})
        {
            CAPTURE(version);
            contents[4] = version;
            mock_filesystem::SetFile(kPath, contents);

            CHECK_FALSE(TrackFileReader::Open(filesystem, kPath));
        }
    }
}

TEST_CASE("track points are stored compactly")
{
    auto point = kPoint;

    THEN("unknown values are still unknown")
    {
        point = {.utc = kPoint.utc, .position = kPoint.position};

        CHECK(StoreAndLoad(point) == point);
    }

    THEN("the altitude is rounded to half meters")
    {
        point.altitude = 25.3f;
        CHECK(StoreAndLoad(point).altitude == 25.5f);

        point.altitude = -25.7f;
        CHECK(StoreAndLoad(point).altitude == -25.5f);

        point.altitude = 0.0f;
        CHECK(StoreAndLoad(point).altitude == 0.0f);
    }

    THEN("the HDOP is rounded to tenths")
    {
        point.hdop = 0.84f;
        CHECK(StoreAndLoad(point).hdop == doctest::Approx(0.8f));
    }

    THEN("values which don't fit are limited, and not unknown")
    {
        point.altitude = 20000.0f;
        // Sent by the GPS when it's really bad
        point.hdop = 99.9f;
        CHECK(StoreAndLoad(point).altitude == 16383.5f);
        CHECK(StoreAndLoad(point).hdop == doctest::Approx(25.4f));

        point.altitude = -20000.0f;
        CHECK(StoreAndLoad(point).altitude == -16383.5f);
    }
}

TEST_SUITE_END();
