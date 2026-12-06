#pragma once

#include <cstdint>
#include <string>
#include <vector>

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

/// A forecast hour. Units as in Weather
struct WeatherHourly
{
    uint32_t time; ///< Seconds since the epoch
    uint16_t wind_direction;
    int8_t temperature;
    WeatherCondition condition;
    uint8_t rain_probability;
    uint8_t wind_speed;

    bool operator==(const WeatherHourly& other) const = default;
};

/// A forecast day, from tomorrow on. Units as in Weather
struct WeatherDaily
{
    uint16_t wind_direction;
    int8_t temperature_high;
    int8_t temperature_low;
    WeatherCondition condition;
    uint8_t rain_probability;
    uint8_t wind_speed;

    bool operator==(const WeatherDaily& other) const = default;
};

/// The forecasts, kept apart from the (more often updated) current weather
struct WeatherForecast
{
    std::vector<WeatherHourly> hourly; ///< Usually from the current hour on
    std::vector<WeatherDaily> daily;   ///< From tomorrow on

    uint32_t updated; ///< The clock when received

    bool operator==(const WeatherForecast& other) const = default;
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

    bool operator==(const Weather& other) const = default;
};
