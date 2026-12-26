#pragma once

#include "filesystem.hh"
#include "hal/i_gps.hh"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

/// A point of a recorded GPS track
struct TrackPoint
{
    /// In seconds since the epoch
    uint32_t utc;
    GpsPosition position;

    /// Since the start of the track
    uint32_t steps {0};
    /// Meters above the mean sea level. Stored with a resolution of half a meter
    std::optional<float> altitude {};
    /// Horizontal dilution of precision. Stored with a resolution of 0.1, up to 25.4
    std::optional<float> hdop {};
    /// In beats per minute
    std::optional<uint8_t> heart_rate {};

    bool operator==(const TrackPoint& other) const = default;
};

/**
 * @brief A point as it's stored in a track file
 *
 * The file is a 16-byte header, with an identifier and the version, followed by one of these per
 * point. All values are little-endian.
 */
class TrackRecord
{
public:
    /// Uninitialized, to read into
    TrackRecord() = default;

    explicit TrackRecord(const TrackPoint& point);

    TrackPoint ToPoint() const;

private:
    uint32_t m_utc;
    float m_latitude;
    float m_longitude;
    uint32_t m_steps;
    // In half meters
    int16_t m_altitude;
    // In tenths
    uint8_t m_hdop;
    uint8_t m_heart_rate;
};
static_assert(sizeof(TrackRecord) == 20);

/// Writes points at the end of a track file. The file is open during the lifetime
class TrackFileWriter
{
public:
    /**
     * @brief Open a track file, and create it if needed
     *
     * An existing file must be a track file, which isn't checked.
     *
     * @param filesystem the filesystem
     * @param path the path of the file, in the filesystem
     *
     * @return the writer, or nullopt if the file can't be written
     */
    static std::optional<TrackFileWriter> Open(const Filesystem& filesystem, std::string_view path);

    /**
     * @brief Write points, which are on the medium afterwards
     *
     * @param records the points to write
     *
     * @return true if all of it was written
     */
    bool Write(std::span<const TrackRecord> records);

private:
    explicit TrackFileWriter(File file);

    File m_file;
};

/// Reads the points of a track file, in order. The file is open during the lifetime
class TrackFileReader
{
public:
    /**
     * @brief Open a track file
     *
     * @param filesystem the filesystem
     * @param path the path of the file, in the filesystem
     *
     * @return the reader, or nullopt if there's no such file, or if it has an unknown format
     */
    static std::optional<TrackFileReader> Open(const Filesystem& filesystem, std::string_view path);

    /// @brief Read the next point, or nullopt at the end of the file
    std::optional<TrackPoint> ReadNext();

private:
    explicit TrackFileReader(File file);

    File m_file;
};
