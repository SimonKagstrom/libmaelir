#include "gadget_bridge_protocol.hh"

#include "json_writer.hh"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <etl/base64_decoder.h>
#include <limits>
#include <ranges>
#include <span>
#include <string>
#include <utility>

namespace
{

constexpr std::string_view kPrefix = "GB(";
constexpr std::string_view kSuffix = ")";

constexpr std::string_view kSetTime = "setTime(";
constexpr std::string_view kSetTimeZone = "E.setTimeZone(";

// UTC-12 to UTC+14 (Kiribati)
constexpr auto kMinTimezoneMinutes = -12 * 60;
constexpr auto kMaxTimezoneMinutes = 14 * 60;

// Unit -> meters. Gadgetbridge passes on what the navigation app shows
constexpr auto kDistanceUnits = std::array {
    std::pair {std::string_view("m"), 1.0},
    std::pair {std::string_view("km"), 1000.0},
    std::pair {std::string_view("ft"), 0.3048},
    std::pair {std::string_view("yd"), 0.9144},
    std::pair {std::string_view("mi"), 1609.344},
};

// Spaces between the value and unit: regular, and (UTF-8) no-break and narrow no-break
constexpr auto kDistanceSpaces = std::array {
    std::string_view(" "),
    std::string_view("\xc2\xa0"),
    std::string_view("\xe2\x80\xaf"),
};

// From Gadgetbridge (BangleJSDeviceSupport, NavigationInfoSpec actions)
constexpr auto kStringToTurn = std::array {
    std::pair {"continue", TurnSymbol::kStraight},
    std::pair {"left", TurnSymbol::kTurnLeft},
    std::pair {"left_slight", TurnSymbol::kTurnSlightLeft},
    std::pair {"left_sharp", TurnSymbol::kTurnSharpLeft},
    std::pair {"right", TurnSymbol::kTurnRight},
    std::pair {"right_slight", TurnSymbol::kTurnSlightRight},
    std::pair {"right_sharp", TurnSymbol::kTurnSharpRight},
    std::pair {"keep_left", TurnSymbol::kForkLeft},
    std::pair {"keep_right", TurnSymbol::kForkRight},
    std::pair {"uturn_left", TurnSymbol::kUturnLeft},
    std::pair {"uturn_right", TurnSymbol::kUturnRight},
    std::pair {"offroute", TurnSymbol::kNone},
    std::pair {"roundabout_right", TurnSymbol::kRoundaboutRight},
    std::pair {"roundabout_left", TurnSymbol::kRoundaboutLeft},
    std::pair {"roundabout_straight", TurnSymbol::kRoundaboutStraight},
    // No roundabout U-turn symbol. Counter-clockwise (right-hand traffic), so a left U-turn
    std::pair {"roundabout_uturn", TurnSymbol::kUturnLeft},
    std::pair {"finish", TurnSymbol::kDestination},
    std::pair {"merge", TurnSymbol::kMerge},
};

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

// The current weather, the hourly (25 × 6 + 5) and daily (7 × 6 + 1) forecasts, and some
// room for fields Gadgetbridge might add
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

    bool Empty() const
    {
        return m_data.empty();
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

TurnSymbol
StringToTurn(std::string_view s)
{
    for (const auto& [key, value] : kStringToTurn)
    {
        if (s == key)
        {
            return value;
        }
    }
    return TurnSymbol::kNone;
}

std::string_view
Trim(std::string_view s)
{
    // Gadgetbridge prefixes lines with \x10 (echo off), and sometimes sends \x03 (Ctrl-C)
    auto is_space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    auto is_junk = [&](char c) { return c == '\x10' || c == '\x03' || is_space(c); };

    while (!s.empty() && is_junk(s.front()))
    {
        s.remove_prefix(1);
    }
    while (!s.empty() && (is_space(s.back()) || s.back() == ';'))
    {
        s.remove_suffix(1);
    }

    return s;
}

// Gadgetbridge sends JavaScript, which can contain \xHH escapes that aren't valid JSON.
// Strings are also ISO-8859-1 (Espruino strings are 8-bit), so convert to UTF-8.
std::string
JsToJson(std::string_view s)
{
    std::string out;
    out.reserve(s.size());

    for (size_t i = 0; i < s.size(); i++)
    {
        const auto c = static_cast<uint8_t>(s[i]);
        if (c >= 0x80)
        {
            out += static_cast<char>(0xc0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3f));
            continue;
        }

        if (s[i] == '\\' && i + 1 < s.size())
        {
            if (s[i + 1] == 'x')
            {
                out += "\\u00";
            }
            else
            {
                out += s[i];
                out += s[i + 1];
            }
            i++;
            continue;
        }

        out += s[i];
    }

    return out;
}

// The argument of e.g., "setTime(" up to the ")", or nullopt if unterminated
std::optional<std::string_view>
CallArgument(std::string_view s)
{
    auto end = s.find(')');
    if (end == std::string_view::npos)
    {
        return std::nullopt;
    }

    return s.substr(0, end);
}

// Hours like "2.0", "-3.5" or "5.75" (a Java float) to minutes, if valid
std::optional<int16_t>
HoursToMinutes(std::string_view hours)
{
    auto is_digit = [](char c) { return c >= '0' && c <= '9'; };

    const auto negative = hours.starts_with('-');
    if (negative)
    {
        hours.remove_prefix(1);
    }

    // By hand, since there's no std::from_chars for floats everywhere
    auto value = 0.0;
    auto digits = 0;
    while (!hours.empty() && is_digit(hours.front()) && digits < 3)
    {
        value = value * 10 + (hours.front() - '0');
        hours.remove_prefix(1);
        digits++;
    }
    if (hours.starts_with('.'))
    {
        hours.remove_prefix(1);
        for (auto scale = 0.1; !hours.empty() && is_digit(hours.front()); scale /= 10)
        {
            value += scale * (hours.front() - '0');
            hours.remove_prefix(1);
        }
    }

    if (digits == 0 || !hours.empty())
    {
        return std::nullopt;
    }

    const auto minutes = std::lround((negative ? -value : value) * 60);
    if (minutes < kMinTimezoneMinutes || minutes > kMaxTimezoneMinutes)
    {
        return std::nullopt;
    }

    return static_cast<int16_t>(minutes);
}

// A string field, or empty if missing or of another type
std::string
GetString(const JsonObject& json, std::string_view key)
{
    return json.Get<std::string>(key).value_or("");
}

// The notification id (a Java int, so possibly negative), or nullopt if missing
std::optional<uint32_t>
GetNotificationId(const JsonObject& json)
{
    return json.Get<int64_t>("id").transform([](auto id) { return static_cast<uint32_t>(id); });
}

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

GadgetBridgeProtocol::GadgetBridgeProtocol(os::TimerManager& timer_manager,
                                           ApplicationState& state,
                                           PostOffice<MSG::AllMessages>& post_office,
                                           IEventNotifier& notifier,
                                           WeatherForecastLimits forecast_limits)
    : m_timer_manager(timer_manager)
    , m_state(state)
    , m_post_office(post_office)
    , m_state_listener(m_state.AttachListener<AS::battery::charging,
                                              AS::battery::soc,
                                              AS::bluetooth::connected,
                                              AS::timezone>(notifier))
    , m_state_cache(m_state)
    , m_forecast_limits(forecast_limits)
{
    m_mailbox = m_post_office.Subscribe<MSG::answer_call,
                                        MSG::decline_call,
                                        MSG::hangup_call,
                                        MSG::user_dismissed_message>(notifier);
}

void
GadgetBridgeProtocol::SendStatus(uint8_t soc, bool charging)
{
    // Gadgetbridge reads "chg" with getInt(), so 0/1 rather than a JSON bool
    Send(JsonWriter().Add("t", "status").Add("bat", soc).Add("chg", charging ? 1 : 0).ToString());
}

void
GadgetBridgeProtocol::SendCallControl(std::string_view command)
{
    // Gadgetbridge maps "n" (case insensitive) to GBDeviceEventCallControl.Event
    Send(JsonWriter().Add("t", "call").Add("n", command).ToString());
}

void
GadgetBridgeProtocol::Poll()
{
    // On changes, and on connect since the phone doesn't remember it
    auto& co = m_state_cache.Pull();
    auto just_connected = false;
    auto battery_changed = false;

    co.OnNewValue<AS::bluetooth::connected>([this, &just_connected](auto connected) {
          if (connected)
          {
              just_connected = true;
          }
          else
          {
              // The phone can't end the navigation anymore
              m_navigation_active_timer = nullptr;
              m_state.Set<AS::navigation::active>(false);
          }
      })
        .OnNewValue<AS::battery::soc>([&battery_changed](auto) { battery_changed = true; })
        .OnNewValue<AS::battery::charging>([&battery_changed](auto) { battery_changed = true; })
        // All-day events start at local midnight
        .OnNewValue<AS::timezone>([this](auto) { PublishCalendar(); });

    // Once, also when several of them changed in the same pull
    if ((just_connected || battery_changed) && co.Get<AS::bluetooth::connected>())
    {
        SendStatus(co.Get<AS::battery::soc>(), co.Get<AS::battery::charging>());
    }
    if (just_connected)
    {
        RequestWeather();
    }


    m_mailbox->Collect()
        .On<MSG::answer_call>([this]() { SendCallControl("accept"); })
        .On<MSG::decline_call>([this]() {
            SendCallControl("reject");
            CallEnded();
        })
        .On<MSG::hangup_call>([this]() {
            SendCallControl("end");
            CallEnded();
        })
        .On<MSG::user_dismissed_message>([this](auto msg) {
            // Back to a Java int, which Gadgetbridge maps to its notification
            Send(JsonWriter()
                     .Add("t", "notify")
                     .Add("id", static_cast<int32_t>(msg->id))
                     .Add("n", "DISMISS")
                     .ToString());
        });
}

std::optional<JsonObject>
GadgetBridgeProtocol::ParseLine(std::string_view line)
{
    line = Trim(line);

    if (!line.starts_with(kPrefix) || !line.ends_with(kSuffix))
    {
        return std::nullopt;
    }
    line.remove_prefix(kPrefix.size());
    line.remove_suffix(kSuffix.size());

    return JsonObject::Parse(JsToJson(line));
}

std::optional<MSG::network_time>
GadgetBridgeProtocol::ParseSetTime(std::string_view line)
{
    line = Trim(line);
    if (!line.starts_with(kSetTime))
    {
        return std::nullopt;
    }
    line.remove_prefix(kSetTime.size());

    // Seconds since the epoch (UTC). Rejects signs, decimals and values not fitting a uint32_t
    auto utc_string = CallArgument(line);
    if (!utc_string)
    {
        return std::nullopt;
    }

    uint32_t utc = 0;
    auto [ptr, ec] =
        std::from_chars(utc_string->data(), utc_string->data() + utc_string->size(), utc);
    if (ec != std::errc() || ptr != utc_string->data() + utc_string->size())
    {
        return std::nullopt;
    }

    MSG::network_time out {utc, std::nullopt};

    // The current offset in hours, so including DST. Optional, and the time is fine without it
    if (auto pos = line.find(kSetTimeZone); pos != std::string_view::npos)
    {
        if (auto hours = CallArgument(line.substr(pos + kSetTimeZone.size())))
        {
            out.timezone_minutes = HoursToMinutes(*hours);
        }
    }

    return out;
}

uint32_t
GadgetBridgeProtocol::DistanceToMeters(std::string_view distance)
{
    auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    auto skip_spaces = [&distance]() {
        for (auto again = true; again;)
        {
            again = false;
            for (auto space : kDistanceSpaces)
            {
                if (distance.starts_with(space))
                {
                    distance.remove_prefix(space.size());
                    again = true;
                }
            }
        }
    };

    skip_spaces();

    // No std::from_chars for floats everywhere, so parse by hand. Both . and , as decimal
    // separator (apps switch to the larger unit before thousands separators are needed)
    auto value = 0.0;
    auto digits = 0;
    while (!distance.empty() && is_digit(distance.front()))
    {
        value = value * 10 + (distance.front() - '0');
        distance.remove_prefix(1);
        digits++;
    }
    if (!distance.empty() && (distance.front() == '.' || distance.front() == ',') &&
        distance.size() > 1 && is_digit(distance[1]))
    {
        distance.remove_prefix(1);
        for (auto scale = 0.1; !distance.empty() && is_digit(distance.front()); scale /= 10)
        {
            value += scale * (distance.front() - '0');
            distance.remove_prefix(1);
            digits++;
        }
    }

    // Also guards against overflow below
    if (digits == 0 || digits > 9)
    {
        return 0;
    }

    skip_spaces();
    while (!distance.empty() && std::isspace(static_cast<unsigned char>(distance.back())))
    {
        distance.remove_suffix(1);
    }

    // Plain numbers are meters
    if (distance.empty())
    {
        return static_cast<uint32_t>(std::lround(value));
    }

    for (const auto& [unit, factor] : kDistanceUnits)
    {
        auto matches = unit.size() == distance.size() &&
                       std::equal(unit.begin(), unit.end(), distance.begin(), [](char a, char b) {
                           return a == std::tolower(static_cast<unsigned char>(b));
                       });
        if (matches)
        {
            return static_cast<uint32_t>(std::lround(value * factor));
        }
    }

    return 0;
}

uint32_t
GadgetBridgeProtocol::RoundDistance(uint32_t meters)
{
    if (meters == 0)
    {
        return 0;
    }

    const uint32_t step = meters < 100 ? 5u : 10u;
    const auto rounded = (static_cast<uint64_t>(meters) + step / 2) / step * step;

    // Round down instead if rounding up would overflow
    if (rounded > std::numeric_limits<uint32_t>::max())
    {
        return meters / step * step;
    }

    return std::max(static_cast<uint32_t>(rounded), step);
}

WeatherCondition
GadgetBridgeProtocol::OwmCodeToCondition(uint32_t code)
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
GadgetBridgeProtocol::GadgetbridgeCodeToCondition(uint8_t code)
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

uint8_t
GadgetBridgeProtocol::ArgbToCalendarColor(uint32_t argb)
{
    constexpr uint8_t kBlue = 0b001;

    // Red, green and blue, in the order of the 3-bit colour's bits
    const auto channels =
        std::array<uint32_t, 3> {(argb >> 16) & 0xff, (argb >> 8) & 0xff, argb & 0xff};
    const auto [low, high] = std::ranges::minmax(channels);
    if (low == high)
    {
        return kBlue;
    }

    // The strongest channel, plus the middle one if nearer the strongest than the weakest, i.e.,
    // the nearest hue. Never all or none of them
    uint8_t out = 0;
    for (auto i = 0uz; i < channels.size(); i++)
    {
        if (channels[i] * 2 > low + high)
        {
            out |= 0b100 >> i;
        }
    }

    return out;
}

uint32_t
GadgetBridgeProtocol::StoredEvent::Start(int16_t timezone_minutes) const
{
    if (!all_day)
    {
        return start;
    }

    return static_cast<uint32_t>(
        std::max<int64_t>(static_cast<int64_t>(start) - timezone_minutes * 60, 0));
}

uint64_t
GadgetBridgeProtocol::StoredEvent::End(int16_t timezone_minutes) const
{
    return static_cast<uint64_t>(Start(timezone_minutes)) + duration;
}

std::optional<GadgetBridgeProtocol::DecodedWeather>
GadgetBridgeProtocol::DecodeWeatherV2(std::string_view data, WeatherForecastLimits limits)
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

    if (reader.Failed())
    {
        return std::nullopt;
    }

    DecodedWeather out {std::move(weather), {}};
    if (reader.Empty())
    {
        // Without the forecasts
        return out;
    }

    // The forecasts, as an array per field with a byte per entry. All entries are read, but
    // only the first are kept
    auto read_field = [&reader](uint32_t count, auto& entries, auto apply) {
        for (auto i = 0u; i < count; i++)
        {
            const auto value = reader.U8();
            if (i < entries.size())
            {
                apply(entries[i], value);
            }
        }
    };
    auto& hourly = out.forecast.hourly;
    auto& daily = out.forecast.daily;

    // Hours are relative to the first, in tenths
    const auto hours = reader.U8();
    const auto first_hour = hours > 0 ? reader.U32() : 0;
    hourly.resize(std::min(hours, limits.hours));

    read_field(hours, hourly, [first_hour](auto& hour, uint8_t value) {
        hour.time = first_hour + value * 360u;
    });
    read_field(hours, hourly, [](auto& hour, uint8_t value) {
        hour.temperature = static_cast<int8_t>(value);
    });
    read_field(hours, hourly, [](auto& hour, uint8_t value) {
        hour.condition = GadgetbridgeCodeToCondition(value);
    });
    read_field(hours, hourly, [](auto& hour, uint8_t value) { hour.wind_speed = value; });
    read_field(hours, hourly, [](auto& hour, uint8_t value) {
        hour.wind_direction = value * 2u; // Halved, to fit a byte
    });
    read_field(hours, hourly, [](auto& hour, uint8_t value) { hour.rain_probability = value; });

    const auto days = reader.U8();
    daily.resize(std::min(days, limits.days));

    read_field(days, daily, [](auto& day, uint8_t value) {
        day.temperature_high = static_cast<int8_t>(value);
    });
    read_field(days, daily, [](auto& day, uint8_t value) {
        day.temperature_low = static_cast<int8_t>(value);
    });
    read_field(days, daily, [](auto& day, uint8_t value) {
        day.condition = GadgetbridgeCodeToCondition(value);
    });
    read_field(days, daily, [](auto& day, uint8_t value) { day.wind_speed = value; });
    read_field(days, daily, [](auto& day, uint8_t value) { day.wind_direction = value * 2u; });
    read_field(days, daily, [](auto& day, uint8_t value) { day.rain_probability = value; });

    // Data after this is ignored, should Gadgetbridge add more
    if (reader.Failed())
    {
        return std::nullopt;
    }

    return out;
}

void
GadgetBridgeProtocol::SetSender(std::function<void(std::string_view)> sender)
{
    m_sender = std::move(sender);
}

void
GadgetBridgeProtocol::Send(std::string json)
{
    // Like the Bangle.js (Espruino println), send one JSON object per line. Gadgetbridge
    // unconditionally strips the character before the \n, so \r\n is required.
    json += "\r\n";
    m_sender(json);
}

void
GadgetBridgeProtocol::PushLine(std::string_view line)
{
    if (auto time = ParseSetTime(line))
    {
        printf("GB: time %u, timezone %d minutes\n",
               static_cast<unsigned>(time->utc),
               time->timezone_minutes.value_or(0));
        m_post_office.Send<MSG::network_time>(*time);
        return;
    }

    // The raw line, since printing the parsed JSON would need another copy of it
    printf("GB: %.*s\n", static_cast<int>(line.size()), line.data());

    auto json = ParseLine(line);
    if (!json)
    {
        printf("GB: ignoring the line\n");
        return;
    }

    const auto type = GetString(*json, "t");
    if (type == "nav")
    {
        HandleNavigationEvent(*json);
    }
    else if (type == "call")
    {
        HandleCallEvent(*json);
    }
    else if (type == "notify")
    {
        HandleNotification(*json);
    }
    else if (type == "notify-")
    {
        HandleNotificationRemoval(*json);
    }
    else if (type == "weather")
    {
        HandleWeather(*json);
    }
    else if (type == "calendar")
    {
        HandleCalendarEvent(*json);
    }
    else if (type == "calendar-")
    {
        HandleCalendarEventRemoval(*json);
    }
    else if (type == "is_gps_active")
    {
        // Has GPS
        Send(JsonWriter()
                 .Add("t", "gps_power")
                 .Add("status", m_state.Get<AS::gps_status>() == GpsStatus::kPositionValid)
                 .ToString());
    }
}

void
GadgetBridgeProtocol::HandleCallEvent(const JsonObject& json)
{
    /*
     * The cmd is the CallSpec command, so something like
     *
     * {"t":"call","cmd":"incoming","name":"Gregor Samsa","number":"+46701234567"}
     * {"t":"call","cmd":"start","name":"","number":""}   (answered)
     * {"t":"call","cmd":"outgoing","name":"Gregor Samsa","number":"+46701234567"}
     * {"t":"call","cmd":"end","name":"","number":""}     (hung up, rejected or missed)
     *
     * cmd can also be "accept", "reject" or "undefined".
     */
    const auto cmd = GetString(json, "cmd");

    if (cmd == "incoming")
    {
        m_post_office.Send<MSG::incoming_call>(
            {GetString(json, "number"), GetString(json, "name")});
        CallStarted();
    }
    else if (cmd == "start")
    {
        // Answered, possibly on the phone
        m_post_office.Send<MSG::call_started>();
        CallStarted();
    }
    else if (cmd == "outgoing")
    {
        // Made from the phone, so nothing to show here. Not followed by "start" when answered
        CallStarted();
    }
    else if (cmd == "end" || cmd == "reject")
    {
        m_post_office.Send<MSG::call_ended>();
        CallEnded();
    }
}

void
GadgetBridgeProtocol::CallStarted()
{
    m_state.Set<AS::call_ongoing>(true);
    m_call_timeout = m_timer_manager.StartTimer(kCallTimeout, [this]() {
        // As if ended from the phone, so that e.g., the incoming call screen is closed
        m_post_office.Send<MSG::call_ended>();
        CallEnded();

        return std::nullopt;
    });
}

void
GadgetBridgeProtocol::CallEnded()
{
    m_state.Set<AS::call_ongoing>(false);
    m_call_timeout = nullptr;
}

void
GadgetBridgeProtocol::HandleNavigationEvent(const JsonObject& json)
{
    /*
     * Something like
     *
     * {"action":"continue","distance":"0 m","eta":"06:46","instr":"towards Larsmässgatan","t":"nav"}
     * {"action":"right","distance":"160 m","eta":"06:46","instr":"Brittmässgatan","t":"nav"}
     *
     * (end navigation)
     * {"t":"nav"}
     */

    // Navigation cancelled immediately
    if (!json.Contains("action"))
    {
        m_navigation_active_timer = nullptr;
        m_state.Set<AS::navigation::active>(false);
        return;
    }

    auto distance = RoundDistance(DistanceToMeters(GetString(json, "distance")));
    auto instr = GetString(json, "instr");
    auto action = GetString(json, "action");

    auto qw = m_state.CheckoutQueuedWriter<AS::navigation::active,
                                           AS::navigation::next_street,
                                           AS::navigation::distance_to_next,
                                           AS::navigation::turn_symbol>();

    qw.Set<AS::navigation::active>(true);
    qw.Set<AS::navigation::next_street>(instr);
    qw.Set<AS::navigation::distance_to_next>(distance);
    qw.Set<AS::navigation::turn_symbol>(StringToTurn(action));

    // Long timeout for the case where the moped is stopped
    m_navigation_active_timer = m_timer_manager.StartTimer(1min, [this]() {
        m_state.Set<AS::navigation::active>(false);

        return std::nullopt;
    });
}

void
GadgetBridgeProtocol::HandleNotification(const JsonObject& json)
{
    /*
     * Something like (the text is cut by Gadgetbridge)
     *
     * {"t":"notify","id":1790422616,"src":"Gmail","title":"Prisjakt","subject":"","sender":"",
     *  "body":"Logga in för att behålla ditt konto\n...","reply":true,
     *  "actions":[{"title":"Archive"},{"title":"Delete"},{"title":"Mark as read"}]}
     *
     * For SMS, src is "SMS Message", the title the contact and sender/tel the number.
     */
    const auto id = GetNotificationId(json);
    if (!id)
    {
        return;
    }

    auto title = GetString(json, "title");
    if (title.empty())
    {
        title = GetString(json, "sender");
    }

    // E.g., an e-mail subject, which goes first in the text
    auto body = GetString(json, "body");
    if (auto subject = GetString(json, "subject"); !subject.empty())
    {
        body = body.empty() ? subject : subject + "\n" + body;
    }

    m_post_office.Send<MSG::message>({*id, GetString(json, "src"), title, body});
}

void
GadgetBridgeProtocol::HandleNotificationRemoval(const JsonObject& json)
{
    // Dismissed on the phone: {"t":"notify-","id":1790422616}
    if (const auto id = GetNotificationId(json))
    {
        m_post_office.Send<MSG::dismiss_message>({*id});
    }
}

void
GadgetBridgeProtocol::HandleCalendarEvent(const JsonObject& json)
{
    /*
     * Added or changed. The texts are cut by Gadgetbridge, and all-day events start at UTC
     * midnight and last whole days:
     *
     * {"t":"calendar","id":2741,"type":0,"timestamp":1765440000,"durationInSeconds":3600,
     *  "title":"Dentist","description":"...","location":"...","calName":"Personal",
     *  "color":-14069085,"allDay":false}
     */
    const auto id = json.Get<int64_t>("id");
    const auto start = json.Get<uint32_t>("timestamp");
    if (!id || !start)
    {
        return;
    }

    auto event = StoredEvent {
        .title = GetString(json, "title"),
        .id = *id,
        .start = *start,
        .duration = json.Get<uint32_t>("durationInSeconds").value_or(0),
        // A Java int
        .color = ArgbToCalendarColor(static_cast<uint32_t>(json.Get<int64_t>("color").value_or(0))),
        .all_day = json.Get<bool>("allDay").value_or(false),
    };

    const auto now = m_state.Get<AS::clock>();
    const auto timezone = m_state.Get<AS::timezone>();

    // A change replaces it
    m_calendar.erase(std::ranges::remove(m_calendar, event.id, &StoredEvent::id).begin(),
                     m_calendar.end());

    // Gadgetbridge only removes ended events at its next sync, so don't let them take a slot
    if (event.End(timezone) > now)
    {
        if (!m_calendar.full())
        {
            m_calendar.push_back(std::move(event));
        }
        else
        {
            // Keep the earliest ones, i.e., drop the one starting last (possibly this one)
            m_calendar_overflow = true;

            auto last = std::ranges::max_element(
                m_calendar, {}, [timezone](const auto& e) { return e.Start(timezone); });
            if (last->Start(timezone) > event.Start(timezone))
            {
                *last = std::move(event);
            }
        }
    }

    m_calendar_updated = std::max(now, 1u);
    PublishCalendar();
}

void
GadgetBridgeProtocol::HandleCalendarEventRemoval(const JsonObject& json)
{
    // Deleted, or outside the synced window: {"t":"calendar-","id":2741}, or several at once
    // as an array
    auto ids = json.GetArray<int64_t>("id");
    if (const auto id = json.Get<int64_t>("id"))
    {
        ids.push_back(*id);
    }
    if (ids.empty())
    {
        return;
    }

    // Unknown ones are ignored, e.g., those which have ended here
    m_calendar.erase(
        std::ranges::remove_if(
            m_calendar, [&ids](const auto& e) { return std::ranges::find(ids, e.id) != ids.end(); })
            .begin(),
        m_calendar.end());

    m_calendar_updated = std::max(m_state.Get<AS::clock>(), 1u);
    PublishCalendar();
}

void
GadgetBridgeProtocol::PublishCalendar()
{
    const auto now = m_state.Get<AS::clock>();
    const auto timezone = m_state.Get<AS::timezone>();

    m_calendar.erase(
        std::ranges::remove_if(m_calendar,
                               [now, timezone](const auto& e) { return e.End(timezone) <= now; })
            .begin(),
        m_calendar.end());

    // By start, and then id for a stable order
    etl::vector<const StoredEvent*, kStoredCalendarEvents> next;
    for (const auto& event : m_calendar)
    {
        next.push_back(&event);
    }
    std::ranges::sort(
        next, {}, [timezone](const auto* e) { return std::pair {e->Start(timezone), e->id}; });

    Calendar calendar {.events = {}, .updated = m_calendar_updated};
    calendar.events.reserve(std::min(next.size(), kPublishedCalendarEvents));
    for (const auto* event : next | std::views::take(kPublishedCalendarEvents))
    {
        calendar.events.push_back({
            .title = event->title,
            .start = event->Start(timezone),
            .duration = event->duration,
            .color = event->color,
        });
    }

    m_state.Set<AS::calendar>(std::move(calendar));

    // Again when the next one ends. Released from its own callback, which is allowed
    m_calendar_timer = nullptr;
    if (m_calendar.empty())
    {
        return;
    }

    // Before the clock is set, until it is. At most a day, since the timeout is 32-bit
    constexpr uint64_t kMaxDelay = 24 * 60 * 60;
    const auto next_end = std::ranges::min(
        m_calendar | std::views::transform([timezone](const auto& e) { return e.End(timezone); }));
    const auto delay = now == 0
                           ? milliseconds(1min)
                           : seconds(static_cast<uint32_t>(std::min(next_end - now, kMaxDelay))) +
                                 kCalendarEndMargin;

    m_calendar_timer = m_timer_manager.StartTimer(delay, [this]() {
        PublishCalendar();
        return std::nullopt;
    });
}

void
GadgetBridgeProtocol::HandleWeather(const JsonObject& json)
{
    /*
     * Version 1 is sent when the phone's weather app updates. Kelvin, % and km/h:
     *
     * {"t":"weather","v":1,"temp":283,"hi":285,"lo":279,"hum":81,"rain":40,"uv":1,"code":500,
     *  "txt":"light rain","wind":12.6,"wdir":225,"loc":"Göteborg"}
     *
     * Version 2 is the reply to RequestWeather(), with the details and forecasts as base64:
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

        // For the forecasts, sunrise etc.
        RequestWeather();
    }
    else if (version == 2)
    {
        auto decoded = DecodeWeatherV2(GetString(json, "d"), m_forecast_limits);
        if (!decoded)
        {
            printf("GB: broken weather data\n");
            return;
        }

        auto& [weather, forecast] = *decoded;
        weather.valid = true;
        weather.updated = now;
        weather.location = GetString(json, "l");
        weather.description = GetString(json, "c");
        forecast.updated = now;

        auto qw = m_state.CheckoutQueuedWriter<AS::weather, AS::weather_forecast>();
        qw.Set<AS::weather>(std::move(weather));
        qw.Set<AS::weather_forecast>(std::move(forecast));
    }
}

void
GadgetBridgeProtocol::RequestWeather()
{
    // Version 2, with forecasts. Gadgetbridge doesn't reply if it has no weather yet
    Send(JsonWriter().Add("t", "weather").Add("v", 2).Add("f", true).ToString());
}
