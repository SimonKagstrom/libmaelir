#include "gadget_bridge_fixture.hh"

#include <etl/base64_encoder.h>

namespace
{

// Builds version 2 weather data, like BangleJSDeviceSupport.handleWeatherV2
class WeatherV2Builder
{
public:
    // Also for negative (int8_t) values
    WeatherV2Builder& U8(int value)
    {
        data.push_back(static_cast<uint8_t>(value));
        return *this;
    }

    WeatherV2Builder& U16(uint16_t value)
    {
        U8(value & 0xff);
        return U8(value >> 8);
    }

    WeatherV2Builder& U32(uint32_t value)
    {
        U16(value & 0xffff);
        return U16(value >> 16);
    }

    // -3 °C, light rain etc.
    WeatherV2Builder& Current()
    {
        return U8(-3)        // Temperature
            .U8(2)           // High
            .U8(-5)          // Low
            .U8(81)          // Humidity
            .U8(40)          // Rain probability
            .U8(36)          // UV index 3.6
            .U8(96)          // Rain (500)
            .U16(1260)       // Wind 12.6 km/h
            .U16(225)        // Wind direction
            .U8(-6)          // Dew point
            .U16(10132)      // Pressure 1013.2 hPa
            .U8(75)          // Cloud cover
            .U32(100000)     // Visibility 10 km
            .U32(1765008000) // Sunrise
            .U32(1765031000) // Sunset
            .U32(1765020000) // Moon rise
            .U32(1765060000) // Moon set
            .U16(180)        // Moon phase
            .U8(-8);         // Feels like
    }

    // As Android Base64.DEFAULT, i.e., with a newline every 76 characters and at the end
    std::string ToBase64() const
    {
        etl::base64_rfc4648_padding_encoder<1024> encoder;
        REQUIRE(encoder.encode_final(data.begin(), data.end()));

        std::string out;
        for (auto i = 0u; i < encoder.size(); i++)
        {
            out += encoder.begin()[i];
            if (i % 76 == 75)
            {
                out += '\n';
            }
        }

        return out + '\n';
    }

    // A complete line from Gadgetbridge, with the newlines escaped
    std::string ToLine() const
    {
        std::string escaped;
        for (auto c : ToBase64())
        {
            escaped += c == '\n' ? std::string("\\n") : std::string(1, c);
        }

        return "\x10GB({\"t\":\"weather\",\"v\":2,\"l\":\"G\xf6teborg\",\"c\":\"light "
               "rain\",\"d\":\"" +
               escaped + "\"})\n";
    }

    std::vector<uint8_t> data;
};

} // namespace

TEST_SUITE_BEGIN("gadget_bridge_weather");

TEST_CASE("weather condition codes are simplified")
{
    using namespace gadget_bridge;

    WHEN("OpenWeatherMap codes arrive")
    {
        THEN("they are grouped")
        {
            CHECK(OwmCodeToCondition(211) == WeatherCondition::kThunderstorm);
            CHECK(OwmCodeToCondition(301) == WeatherCondition::kDrizzle);
            CHECK(OwmCodeToCondition(500) == WeatherCondition::kRain);
            CHECK(OwmCodeToCondition(504) == WeatherCondition::kRain);
            CHECK(OwmCodeToCondition(511) == WeatherCondition::kSleet);
            CHECK(OwmCodeToCondition(520) == WeatherCondition::kShowers);
            CHECK(OwmCodeToCondition(531) == WeatherCondition::kShowers);
            CHECK(OwmCodeToCondition(600) == WeatherCondition::kSnow);
            CHECK(OwmCodeToCondition(611) == WeatherCondition::kSleet);
            CHECK(OwmCodeToCondition(616) == WeatherCondition::kSleet);
            CHECK(OwmCodeToCondition(622) == WeatherCondition::kSnow);
            CHECK(OwmCodeToCondition(741) == WeatherCondition::kFog);
            CHECK(OwmCodeToCondition(771) == WeatherCondition::kWindy);
            CHECK(OwmCodeToCondition(781) == WeatherCondition::kWindy);
            CHECK(OwmCodeToCondition(800) == WeatherCondition::kClear);
            CHECK(OwmCodeToCondition(801) == WeatherCondition::kFewClouds);
            CHECK(OwmCodeToCondition(802) == WeatherCondition::kCloudy);
            CHECK(OwmCodeToCondition(803) == WeatherCondition::kCloudy);
            CHECK(OwmCodeToCondition(804) == WeatherCondition::kOvercast);
        }
    }

    WHEN("unknown OpenWeatherMap codes arrive")
    {
        THEN("they are unknown")
        {
            CHECK(OwmCodeToCondition(0) == WeatherCondition::kUnknown);
            CHECK(OwmCodeToCondition(199) == WeatherCondition::kUnknown);
            CHECK(OwmCodeToCondition(400) == WeatherCondition::kUnknown);
            CHECK(OwmCodeToCondition(805) == WeatherCondition::kUnknown);
            CHECK(OwmCodeToCondition(900) == WeatherCondition::kUnknown);
            CHECK(OwmCodeToCondition(0xffffffff) == WeatherCondition::kUnknown);
        }
    }

    WHEN("Gadgetbridge codes arrive")
    {
        THEN("they are mapped through the OpenWeatherMap code")
        {
            CHECK(GadgetbridgeCodeToCondition(0) == WeatherCondition::kThunderstorm);
            CHECK(GadgetbridgeCodeToCondition(9) == WeatherCondition::kThunderstorm);
            CHECK(GadgetbridgeCodeToCondition(32) == WeatherCondition::kDrizzle);
            CHECK(GadgetbridgeCodeToCondition(96) == WeatherCondition::kRain);
            CHECK(GadgetbridgeCodeToCondition(101) == WeatherCondition::kSleet);   // 511
            CHECK(GadgetbridgeCodeToCondition(102) == WeatherCondition::kShowers); // 520
            CHECK(GadgetbridgeCodeToCondition(128) == WeatherCondition::kSnow);
            CHECK(GadgetbridgeCodeToCondition(131) == WeatherCondition::kSleet); // 611
            CHECK(GadgetbridgeCodeToCondition(160) == WeatherCondition::kFog);
            CHECK(GadgetbridgeCodeToCondition(168) == WeatherCondition::kWindy); // 771
            CHECK(GadgetbridgeCodeToCondition(192) == WeatherCondition::kClear);
            CHECK(GadgetbridgeCodeToCondition(193) == WeatherCondition::kFewClouds);
            CHECK(GadgetbridgeCodeToCondition(196) == WeatherCondition::kOvercast);
        }
    }

    WHEN("unknown Gadgetbridge codes arrive")
    {
        THEN("they are unknown")
        {
            // Past the end of a group, or index -1 (the end of the previous group)
            CHECK(GadgetbridgeCodeToCondition(10) == WeatherCondition::kUnknown);
            CHECK(GadgetbridgeCodeToCondition(31) == WeatherCondition::kUnknown);
            CHECK(GadgetbridgeCodeToCondition(63) == WeatherCondition::kUnknown);
            CHECK(GadgetbridgeCodeToCondition(64) == WeatherCondition::kUnknown);
            CHECK(GadgetbridgeCodeToCondition(197) == WeatherCondition::kUnknown);
            CHECK(GadgetbridgeCodeToCondition(224) == WeatherCondition::kUnknown);
            CHECK(GadgetbridgeCodeToCondition(255) == WeatherCondition::kUnknown);
        }
    }
}

TEST_CASE("version 2 weather data is decoded")
{
    WeatherV2Builder builder;
    builder.Current();

    WHEN("the current weather arrives, without forecasts")
    {
        auto decoded = gadget_bridge::DecodeWeatherV2(builder.ToBase64());
        REQUIRE(decoded);
        const auto& weather = *decoded;

        THEN("it's decoded and rounded")
        {
            CHECK(weather.temperature == -3);
            CHECK(weather.temperature_high == 2);
            CHECK(weather.temperature_low == -5);
            CHECK(weather.humidity == 81);
            CHECK(weather.rain_probability == 40);
            CHECK(weather.uv_index == 4);
            CHECK(weather.condition == WeatherCondition::kRain);
            CHECK(weather.wind_speed == 13);
            CHECK(weather.wind_direction == 225);
            CHECK(weather.sunrise == 1765008000);
            CHECK(weather.sunset == 1765031000);
            CHECK(weather.feels_like == -8);
        }
        AND_THEN("the rest is left for the caller")
        {
            CHECK(weather.valid == false);
            CHECK(weather.location == "");
        }
    }

    WHEN("the largest forecasts arrive as well")
    {
        // As many as Gadgetbridge sends: hours with a timestamp, days, 6 fields each
        constexpr auto kHours = 25;
        constexpr auto kDays = 7;

        builder.U8(kHours).U32(1765011600);
        for (auto i = 0; i < kHours * 6; i++)
        {
            builder.U8(i % kHours);
        }
        builder.U8(kDays);
        for (auto i = 0; i < kDays * 6; i++)
        {
            builder.U8(i % kDays);
        }
        // Data Gadgetbridge might add in the future
        builder.U8(1).U8(2);

        THEN("they are ignored, and the current weather decoded")
        {
            auto decoded = gadget_bridge::DecodeWeatherV2(builder.ToBase64());
            REQUIRE(decoded);
            CHECK(decoded->temperature == -3);
            CHECK(decoded->feels_like == -8);
        }
    }

    WHEN("truncated forecasts arrive")
    {
        builder.U8(2).U32(1765011600).U8(0).U8(15).U8(-4);

        THEN("they are ignored as well")
        {
            auto decoded = gadget_bridge::DecodeWeatherV2(builder.ToBase64());
            REQUIRE(decoded);
            CHECK(decoded->temperature == -3);
        }
    }

    WHEN("the data is without line breaks")
    {
        auto base64 = builder.ToBase64();
        std::erase(base64, '\n');

        THEN("it's decoded as well")
        {
            auto decoded = gadget_bridge::DecodeWeatherV2(base64);
            REQUIRE(decoded);
            CHECK(decoded->temperature == -3);
        }
    }

    WHEN("the current weather is truncated")
    {
        builder.data.pop_back();

        THEN("it's rejected")
        {
            CHECK(gadget_bridge::DecodeWeatherV2(builder.ToBase64()) == std::nullopt);
        }
    }

    WHEN("forecasts larger than Gadgetbridge sends arrive")
    {
        constexpr auto kTooMany = 40;

        WeatherV2Builder hourly = builder;
        hourly.U8(kTooMany).U32(1765011600);
        for (auto i = 0; i < kTooMany * 6 + 1; i++)
        {
            hourly.U8(0);
        }

        WeatherV2Builder daily = builder;
        daily.U8(0).U8(kTooMany);
        for (auto i = 0; i < kTooMany * 6; i++)
        {
            daily.U8(0);
        }

        THEN("they don't fit the decode buffer, and are rejected")
        {
            CHECK(gadget_bridge::DecodeWeatherV2(hourly.ToBase64()) == std::nullopt);
            CHECK(gadget_bridge::DecodeWeatherV2(daily.ToBase64()) == std::nullopt);
        }
    }

    WHEN("broken base64 arrives")
    {
        auto base64 = builder.ToBase64();

        THEN("it's rejected")
        {
            CHECK(gadget_bridge::DecodeWeatherV2("") == std::nullopt);
            CHECK(gadget_bridge::DecodeWeatherV2("\n") == std::nullopt);
            CHECK(gadget_bridge::DecodeWeatherV2("Simon!") == std::nullopt);
            CHECK(gadget_bridge::DecodeWeatherV2("atob(\"" + base64 + "\")") ==
                  std::nullopt);
            CHECK(gadget_bridge::DecodeWeatherV2(base64 + "=AAAA") == std::nullopt);
            CHECK(gadget_bridge::DecodeWeatherV2(base64.substr(0, 10)) == std::nullopt);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "weather from Gadgetbridge is stored")
{
    ble_pool.Start("ble");
    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);

    state.Set<AS::clock>(1765000000);

    REQUIRE(state.Get<AS::weather>()->valid == false);

    WHEN("version 1 weather arrives")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"weather\",\"v\":1,\"temp\":283,\"hi\":285,\"lo\":263,"
                   "\"hum\":81,\"rain\":40,\"uv\":1,\"code\":521,\"txt\":\"shower rain\","
                   "\"wind\":12.6,\"wdir\":225,\"loc\":\"G\xf6teborg\"})\n");
        DoRunLoop();

        THEN("it's stored, in °C")
        {
            auto weather = state.Get<AS::weather>();
            CHECK(weather->valid == true);
            CHECK(weather->updated == 1765000000);
            CHECK(weather->location == "Göteborg");
            CHECK(weather->description == "shower rain");
            CHECK(weather->condition == WeatherCondition::kShowers);
            CHECK(weather->temperature == 10);
            CHECK(weather->temperature_high == 12);
            CHECK(weather->temperature_low == -10);
            CHECK(weather->humidity == 81);
            CHECK(weather->rain_probability == 40);
            CHECK(weather->uv_index == 1);
            CHECK(weather->wind_speed == 13);
            CHECK(weather->wind_direction == 225);
        }
        AND_THEN("version 2 is requested, for the details")
        {
            CHECK(srv.notified[tx[0]] == kWeatherRequest);
        }
    }

    WHEN("version 2 weather arrives, with forecasts")
    {
        // 13 hours and one day, which are ignored
        WeatherV2Builder builder;
        builder.Current().U8(13).U32(1765000800);
        for (auto i = 0; i < 13 * 6; i++)
        {
            builder.U8(i % 13);
        }
        builder.U8(1).U8(3).U8(-6).U8(193).U8(8).U8(0).U8(10);

        srv.Inject(kRxCharacteristicUuid, builder.ToLine());
        DoRunLoop();

        THEN("it's stored")
        {
            auto weather = state.Get<AS::weather>();
            CHECK(weather->valid == true);
            CHECK(weather->updated == 1765000000);
            CHECK(weather->location == "Göteborg");
            CHECK(weather->description == "light rain");
            CHECK(weather->temperature == -3);
            CHECK(weather->sunrise == 1765008000);
        }
        AND_THEN("nothing is requested")
        {
            CHECK(srv.notified[tx[0]] == "");
        }

        AND_WHEN("version 1 weather arrives later")
        {
            state.Set<AS::clock>(1765003600);
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"weather\",\"v\":1,\"temp\":275,\"code\":800,"
                       "\"txt\":\"clear sky\",\"loc\":\"Lerum\"})\n");
            DoRunLoop();

            THEN("the current weather is replaced")
            {
                auto weather = state.Get<AS::weather>();
                CHECK(weather->updated == 1765003600);
                CHECK(weather->location == "Lerum");
                CHECK(weather->condition == WeatherCondition::kClear);
                CHECK(weather->temperature == 2);
            }
            AND_THEN("missing fields are zero")
            {
                auto weather = state.Get<AS::weather>();
                CHECK(weather->temperature_high == 0);
                CHECK(weather->humidity == 0);
                CHECK(weather->wind_speed == 0);
            }
            AND_THEN("the details are kept until requested again")
            {
                auto weather = state.Get<AS::weather>();
                CHECK(weather->sunrise == 1765008000);
                CHECK(weather->feels_like == -8);
                CHECK(srv.notified[tx[0]] == kWeatherRequest);
            }
        }

        AND_WHEN("broken weather arrives")
        {
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"weather\",\"v\":2,\"l\":\"Lerum\",\"d\":\"Simon\"})\n");
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"weather\",\"v\":2,\"l\":\"Lerum\"})\n");
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"weather\",\"v\":3,\"temp\":275,\"loc\":\"Lerum\"})\n");
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"weather\",\"v\":1,\"loc\":\"Lerum\"})\n");
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"weather\",\"v\":\"Simon\",\"temp\":\"Simon\"})\n");
            DoRunLoop();

            THEN("the last weather is kept")
            {
                auto weather = state.Get<AS::weather>();
                CHECK(weather->location == "Göteborg");
                CHECK(weather->temperature == -3);
                CHECK(srv.notified[tx[0]] == "");
            }
        }
    }

    WHEN("version 1 weather without a version and with broken fields arrives")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"weather\",\"temp\":100000,\"hi\":0,\"lo\":\"cold\","
                   "\"hum\":300,\"rain\":-5,\"code\":-1,\"wind\":-3.5,\"wdir\":null})\n");
        DoRunLoop();

        THEN("it's clamped, and broken fields are zero")
        {
            auto weather = state.Get<AS::weather>();
            CHECK(weather->valid == true);
            CHECK(weather->temperature == 127);
            CHECK(weather->temperature_high == -128);
            CHECK(weather->temperature_low == 0);
            CHECK(weather->humidity == 255);
            CHECK(weather->rain_probability == 0);
            CHECK(weather->condition == WeatherCondition::kUnknown);
            CHECK(weather->wind_speed == 0);
            CHECK(weather->wind_direction == 0);
            CHECK(weather->location == "");
        }
    }

    WHEN("the phone connects")
    {
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();

        THEN("the weather is requested")
        {
            CHECK(srv.notified[tx[0]].contains(kWeatherRequest));
        }
    }
}

TEST_SUITE_END();
