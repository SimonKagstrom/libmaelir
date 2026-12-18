#include "gadget_bridge_navigation.hh"

#include "gadget_bridge_parse.hh"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <utility>

using namespace gadget_bridge;

namespace
{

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

} // namespace

uint32_t
gadget_bridge::DistanceToMeters(std::string_view distance)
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
gadget_bridge::RoundDistance(uint32_t meters)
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

GadgetBridgeNavigation::GadgetBridgeNavigation(os::TimerManager& timer_manager,
                                               ApplicationState& state)
    : m_timer_manager(timer_manager)
    , m_state(state)
{
}

void
GadgetBridgeNavigation::Handle(const JsonObject& json)
{
    /*
     * Something like
     *
     * {"action":"continue","distance":"0 m","eta":"06:46","instr":"towards Larsmässgatan","t":"nav"}
     * {"action":"right","distance":"160 m","eta":"06:46","instr":"Brittmässgatan","t":"nav"}
     *
     * (end navigation)
     * {"t":"nav"}
     */

    // Navigation cancelled immediately
    if (!json.Contains("action"))
    {
        End();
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
    m_active_timer = m_timer_manager.StartTimer(kActiveTimeout, [this]() {
        m_state.Set<AS::navigation::active>(false);

        return std::nullopt;
    });
}

void
GadgetBridgeNavigation::OnDisconnected()
{
    End();
}

void
GadgetBridgeNavigation::End()
{
    m_active_timer = nullptr;
    m_state.Set<AS::navigation::active>(false);
}
