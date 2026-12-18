#include "gadget_bridge_parse.hh"

#include <cctype>
#include <charconv>
#include <cmath>

namespace
{

constexpr std::string_view kPrefix = "GB(";
constexpr std::string_view kSuffix = ")";

constexpr std::string_view kSetTime = "setTime(";
constexpr std::string_view kSetTimeZone = "E.setTimeZone(";

// UTC-12 to UTC+14 (Kiribati)
constexpr auto kMinTimezoneMinutes = -12 * 60;
constexpr auto kMaxTimezoneMinutes = 14 * 60;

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

} // namespace

namespace gadget_bridge
{

std::optional<JsonObject>
ParseLine(std::string_view line)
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
ParseSetTime(std::string_view line)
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

std::string
GetString(const JsonObject& json, std::string_view key)
{
    return json.Get<std::string>(key).value_or("");
}

} // namespace gadget_bridge
