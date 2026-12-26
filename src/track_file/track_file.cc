#include "track_file.hh"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

// The values are stored as they are in memory
static_assert(std::endian::native == std::endian::little);

namespace
{

struct Header
{
    std::array<char, 4> identifier;
    uint32_t version;
    std::array<uint32_t, 2> reserved;

    bool operator==(const Header& other) const = default;
};
static_assert(sizeof(Header) == 16);

// Version 1 had no steps, and isn't supported
constexpr auto kHeader = Header {.identifier = {'T', 'R', 'C', 'K'}, .version = 2, .reserved = {}};

constexpr auto kAltitudeScale = 2.0f;
constexpr auto kUnknownAltitude = std::numeric_limits<int16_t>::min();

constexpr auto kHdopScale = 10.0f;
constexpr auto kUnknownHdop = std::numeric_limits<uint8_t>::max();

constexpr uint8_t kUnknownHeartRate = 0;

// Rounded, and limited to what fits. The unknown values are outside of the limits
template <typename T>
T
Pack(float value, float scale, T min, T max)
{
    return static_cast<T>(
        std::lround(std::clamp(value * scale, static_cast<float>(min), static_cast<float>(max))));
}

} // namespace

TrackRecord::TrackRecord(const TrackPoint& point)
    : m_utc(point.utc)
    , m_latitude(point.position.latitude)
    , m_longitude(point.position.longitude)
    , m_steps(point.steps)
    , m_altitude(point.altitude ? Pack<int16_t>(*point.altitude,
                                                kAltitudeScale,
                                                kUnknownAltitude + 1,
                                                std::numeric_limits<int16_t>::max())
                                : kUnknownAltitude)
    , m_hdop(point.hdop ? Pack<uint8_t>(*point.hdop, kHdopScale, 0, kUnknownHdop - 1)
                        : kUnknownHdop)
    , m_heart_rate(point.heart_rate.value_or(kUnknownHeartRate))
{
}

TrackPoint
TrackRecord::ToPoint() const
{
    auto out = TrackPoint {.utc = m_utc,
                           .position = {.latitude = m_latitude, .longitude = m_longitude},
                           .steps = m_steps};

    if (m_altitude != kUnknownAltitude)
    {
        out.altitude = m_altitude / kAltitudeScale;
    }
    if (m_hdop != kUnknownHdop)
    {
        out.hdop = m_hdop / kHdopScale;
    }
    if (m_heart_rate != kUnknownHeartRate)
    {
        out.heart_rate = m_heart_rate;
    }

    return out;
}


TrackFileWriter::TrackFileWriter(File file)
    : m_file(std::move(file))
{
}

std::optional<TrackFileWriter>
TrackFileWriter::Open(const Filesystem& filesystem, std::string_view path)
{
    auto file = filesystem.OpenWritable(path);
    if (!file)
    {
        return std::nullopt;
    }

    // New, or nothing could be written the last time
    if (file->Size() == 0 && !file->Write(std::as_bytes(std::span(&kHeader, 1))))
    {
        return std::nullopt;
    }

    return TrackFileWriter(std::move(*file));
}

bool
TrackFileWriter::Write(std::span<const TrackRecord> records)
{
    return m_file.Write(std::as_bytes(records)) && m_file.Sync();
}


TrackFileReader::TrackFileReader(File file)
    : m_file(std::move(file))
{
}

std::optional<TrackFileReader>
TrackFileReader::Open(const Filesystem& filesystem, std::string_view path)
{
    auto file = filesystem.OpenReadOnly(path);
    if (!file)
    {
        return std::nullopt;
    }

    Header header;
    if (file->Read(std::as_writable_bytes(std::span(&header, 1))) != sizeof(header) ||
        header != kHeader)
    {
        return std::nullopt;
    }

    return TrackFileReader(std::move(*file));
}

std::optional<TrackPoint>
TrackFileReader::ReadNext()
{
    TrackRecord record;
    if (m_file.Read(std::as_writable_bytes(std::span(&record, 1))) != sizeof(record))
    {
        return std::nullopt;
    }

    return record.ToPoint();
}
