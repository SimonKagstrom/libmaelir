#pragma once

#include "hal/i_gps.hh"

#include <cstdint>
#include <optional>

enum class GpsStatus : uint8_t
{
    kSilent,
    kNoFix,
    kPositionValid,

    kValueCount,
};

struct GpsData
{
    GpsPosition position;

    float speed;   ///< Speed in knots
    float heading; ///< Heading in degrees

    /// Meters above the mean sea level, if known
    std::optional<float> altitude {};
    /// Horizontal dilution of precision, if known. Lower is better, and below 2 is good
    std::optional<float> hdop {};

    bool operator==(const GpsData& other) const = default;
};
