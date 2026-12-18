#include "gadget_bridge_weather.hh"

#include "gadget_bridge_parse.hh"
#include "json_writer.hh"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <etl/base64_decoder.h>
#include <limits>
#include <span>

using namespace gadget_bridge;

namespace
{

// Gadgetbridge (BangleJSDeviceSupport.conditionCodeMapping) sends version 2 condition codes
// as the index of the OpenWeatherMap code in its group, plus 32 times the group
constexpr auto kThunderstormCodes =
    std::to_array<uint16_t>({200, 201, 202, 210, 211, 212, 221, 230, 231, 232});
constexpr auto kDrizzleCodes =
    std::to_array<uint16_t>({300, 301, 302, 310, 311, 312, 313, 314, 321});
constexpr auto kRainCodes =
    std::to_array<uint16_t>({500, 501, 502, 503, 504, 511, 520, 521, 522, 531});
constexpr auto kSnowCodes =
    std::to_array<uint16_t>({600, 601, 602, 611, 612, 613, 615, 616, 620, 621, 622});
constexpr auto kAtmosphereCodes =
    std::to_array<uint16_t>({701, 711, 721, 731, 741, 751, 761, 762, 771, 781});
constexpr auto kCloudCodes = std::to_array<uint16_t>({800, 801, 802, 803, 804});

// Group 2 (4xx) is unused
constexpr auto kGadgetbridgeConditionGroups = std::array<std::span<const uint16_t>, 7> {
    kThunderstormCodes, kDrizzleCodes, {}, kRainCodes, kSnowCodes, kAtmosphereCodes, kCloudCodes};

// The temperatures are in Kelvin, and Gadgetbridge itself uses 273 for °C
constexpr auto kKelvinOffset = 273;

// The current weather, the hourly (25 × 6 + 5) and daily (7 × 6 + 1) forecasts should
// Gadgetbridge send them anyway (they are ignored), and some room for fields it might add
constexpr auto kMaxWeatherV2Size = 38 + 155 + 43 + 20;

// Little-endian values of the version 2 weather. Reading past the end fails, and gives 0
class ByteReader
{
public:
    explicit ByteReader(std::span<const uint8_t> data)
        : m_data(data)
    {
    }

    void Skip(size_t bytes)
    {
        if (bytes > m_data.size())
        {
            m_failed = true;
            m_data = {};
            return;
        }
        m_data = m_data.subspan(bytes);
    }

    uint8_t U8()
    {
        return Read(1);
    }

    int8_t S8()
    {
        return static_cast<int8_t>(Read(1));
    }

    uint16_t U16()
    {
        return Read(2);
    }

    uint32_t U32()
    {
        return Read(4);
    }

    bool Failed() const
    {
        return m_failed;
    }

private:
    uint32_t Read(size_t bytes)
    {
        if (bytes > m_data.size())
        {
            Skip(bytes);
            return 0;
        }

        uint32_t value = 0;
        for (auto i = 0u; i < bytes; i++)
        {
            value |= static_cast<uint32_t>(m_data[i]) << (8 * i);
        }
        m_data = m_data.subspan(bytes);

        return value;
    }

    std::span<const uint8_t> m_data;
    bool m_failed {false};
};

// An integer field limited to the range of T, or the fallback if missing or of another type
template <std::integral T>
T
GetClamped(const JsonObject& json, std::string_view key, int64_t fallback = 0)
{
    return static_cast<T>(std::clamp<int64_t>(json.Get<int64_t>(key).value_or(fallback),
                                              std::numeric_limits<T>::min(),
                                              std::numeric_limits<T>::max()));
}

// A Kelvin field in °C, or 0 °C if missing
int8_t
GetCelsius(const JsonObject& json, std::string_view key)
{
    return static_cast<int8_t>(
        std::clamp<int64_t>(json.Get<int64_t>(key).value_or(kKelvinOffset) - kKelvinOffset,
                            std::numeric_limits<int8_t>::min(),
                            std::numeric_limits<int8_t>::max()));
}

} // namespace

WeatherCondition
gadget_bridge::OwmCodeToCondition(uint32_t code)
{
    // https://openweathermap.org/weather-conditions
    switch (code)
    {
    case 511:
        return WeatherCondition::kSleet; // Freezing rain
    case 771:
    case 781:
        return WeatherCondition::kWindy;
    case 800:
        return WeatherCondition::kClear;
    case 801:
        return WeatherCondition::kFewClouds;
    case 802:
    case 803:
        return WeatherCondition::kCloudy;
    case 804:
        return WeatherCondition::kOvercast;
    default:
        break;
    }

    switch (code / 100)
    {
    case 2:
        return WeatherCondition::kThunderstorm;
    case 3:
        return WeatherCondition::kDrizzle;
    case 5:
        return code < 520 ? WeatherCondition::kRain : WeatherCondition::kShowers;
    case 6:
        return code >= 611 && code < 620 ? WeatherCondition::kSleet : WeatherCondition::kSnow;
    case 7:
        return WeatherCondition::kFog;
    default:
        return WeatherCondition::kUnknown;
    }
}

WeatherCondition
gadget_bridge::GadgetbridgeCodeToCondition(uint8_t code)
{
    // Unknown codes are sent as index -1, i.e., the end of the previous group (or 255)
    const auto group = code / 32u;
    const auto index = code % 32u;

    if (group >= kGadgetbridgeConditionGroups.size() ||
        index >= kGadgetbridgeConditionGroups[group].size())
    {
        return WeatherCondition::kUnknown;
    }

    return OwmCodeToCondition(kGadgetbridgeConditionGroups[group][index]);
}

std::optional<Weather>
gadget_bridge::DecodeWeatherV2(std::string_view data)
{
    // Android Base64.DEFAULT adds line breaks, which the decoder doesn't accept
    std::string base64;
    base64.reserve(data.size());
    std::ranges::copy_if(data, std::back_inserter(base64), [](char c) {
        return std::isspace(static_cast<unsigned char>(c)) == 0;
    });

    etl::base64_rfc4648_padding_decoder<kMaxWeatherV2Size> decoder;
    if (!decoder.decode_final(base64.begin(), base64.end()) || decoder.error())
    {
        return std::nullopt;
    }

    /*
     * From BangleJSDeviceSupport.handleWeatherV2. The current weather, in °C, km/h etc.
     * Scaled values are rounded
     */
    ByteReader reader({decoder.begin(), decoder.size()});
    Weather weather {};

    weather.temperature = reader.S8();
    weather.temperature_high = reader.S8();
    weather.temperature_low = reader.S8();
    weather.humidity = reader.U8();
    weather.rain_probability = reader.U8();
    weather.uv_index = static_cast<uint8_t>((reader.U8() + 5u) / 10u); // Tenths
    weather.condition = GadgetbridgeCodeToCondition(reader.U8());
    weather.wind_speed = static_cast<uint16_t>((reader.U16() + 50u) / 100u); // Hundredths
    weather.wind_direction = reader.U16();
    reader.Skip(1 + 2 + 1 + 4); // Dew point, pressure, cloud cover and visibility
    weather.sunrise = reader.U32();
    weather.sunset = reader.U32();
    reader.Skip(4 + 4 + 2); // Moon rise, set and phase
    weather.feels_like = reader.S8();

    // The forecasts after this are ignored
    if (reader.Failed())
    {
        return std::nullopt;
    }

    return weather;
}

GadgetBridgeWeather::GadgetBridgeWeather(ApplicationState& state, GadgetBridgeSender& sender)
    : m_state(state)
    , m_sender(sender)
{
}

void
GadgetBridgeWeather::Handle(const JsonObject& json)
{
    /*
     * Version 1 is sent when the phone's weather app updates. Kelvin, % and km/h:
     *
     * {"t":"weather","v":1,"temp":283,"hi":285,"lo":279,"hum":81,"rain":40,"uv":1,"code":500,
     *  "txt":"light rain","wind":12.6,"wdir":225,"loc":"Göteborg"}
     *
     * Version 2 is the reply to Request(), with the details as base64:
     *
     * {"t":"weather","v":2,"l":"Göteborg","c":"light rain","d":"<base64>"}
     */
    const auto version = json.Get<int64_t>("v").value_or(1);
    const auto now = m_state.Get<AS::clock>();

    if (version == 1)
    {
        if (!json.Get<int64_t>("temp"))
        {
            return;
        }

        // Keeps the details from version 2 (e.g., sunrise) until replaced by the request below
        auto weather = *m_state.Get<AS::weather>();

        weather.valid = true;
        weather.updated = now;
        weather.location = GetString(json, "loc");
        weather.description = GetString(json, "txt");
        weather.condition = OwmCodeToCondition(GetClamped<uint32_t>(json, "code"));
        weather.temperature = GetCelsius(json, "temp");
        weather.temperature_high = GetCelsius(json, "hi");
        weather.temperature_low = GetCelsius(json, "lo");
        weather.humidity = GetClamped<uint8_t>(json, "hum");
        weather.rain_probability = GetClamped<uint8_t>(json, "rain");
        weather.uv_index = GetClamped<uint8_t>(json, "uv");
        weather.wind_speed = static_cast<uint16_t>(
            std::clamp(std::lround(json.Get<float>("wind").value_or(0)), 0l, 0xffffl));
        weather.wind_direction = GetClamped<uint16_t>(json, "wdir");

        m_state.Set<AS::weather>(std::move(weather));

        // For sunrise etc.
        Request();
    }
    else if (version == 2)
    {
        auto weather = DecodeWeatherV2(GetString(json, "d"));
        if (!weather)
        {
            printf("GB: broken weather data\n");
            return;
        }

        weather->valid = true;
        weather->updated = now;
        weather->location = GetString(json, "l");
        weather->description = GetString(json, "c");

        m_state.Set<AS::weather>(std::move(*weather));
    }
}

void
GadgetBridgeWeather::Request()
{
    // Version 2, without forecasts. Gadgetbridge doesn't reply if it has no weather yet
    m_sender.Send(JsonWriter().Add("t", "weather").Add("v", 2).Add("f", false).ToString());
}
