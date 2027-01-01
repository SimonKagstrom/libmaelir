#pragma once

#include <cstdint>
#include <string>

/// Simplified OpenWeatherMap condition codes (which Gadgetbridge uses)
enum class WeatherCondition : uint8_t
{
    kUnknown,
    kClear,        // 800
    kFewClouds,    // 801
    kCloudy,       // 802, 803
    kOvercast,     // 804
    kFog,          // 701-762: mist, haze, fog, but also smoke, dust and ash
    kWindy,        // 771, 781: squalls and tornado
    kDrizzle,      // 3xx
    kRain,         // 500-504
    kShowers,      // 520-531
    kSleet,        // 511, 611-616: freezing rain, sleet, rain and snow
    kSnow,         // 600-602, 620-622
    kThunderstorm, // 2xx

    kValueCount,
};

/// The current weather. Sorted by size
struct Weather
{
    std::string location;
    std::string description; ///< E.g., "light rain", in the phone's language

    uint32_t updated; ///< The clock when received
    uint32_t sunrise; ///< Seconds since the epoch, or 0 if unknown
    uint32_t sunset;  ///< Seconds since the epoch, or 0 if unknown

    uint16_t wind_speed;     ///< km/h
    uint16_t wind_direction; ///< Degrees, where it comes from

    bool valid; ///< False until received
    WeatherCondition condition;

    int8_t temperature;      ///< °C
    int8_t temperature_high; ///< °C, today
    int8_t temperature_low;  ///< °C, today
    int8_t feels_like;       ///< °C

    uint8_t humidity;         ///< %
    uint8_t rain_probability; ///< %
    uint8_t uv_index;         ///< 0-15

    /**
     * @brief If the time is outside sunrise to sunset, or false if they are unknown. Only the time
     * of day matters, since they might be from an earlier day
     *
     * @param utc the time, e.g., AS::clock
     */
    constexpr bool IsNight(uint32_t utc) const
    {
        constexpr uint32_t kSecondsPerDay = 24 * 60 * 60;

        if (sunrise == 0 || sunset <= sunrise)
        {
            return false;
        }

        const auto since_sunrise =
            (utc % kSecondsPerDay + kSecondsPerDay - sunrise % kSecondsPerDay) % kSecondsPerDay;

        return since_sunrise >= sunset - sunrise;
    }

    bool operator==(const Weather& other) const = default;
};
