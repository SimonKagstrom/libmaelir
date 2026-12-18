#pragma once

#include "application_state.hh"
#include "json_object.hh"
#include "timer_manager.hh"

#include <string_view>

namespace gadget_bridge
{

/**
 * Convert a Gadgetbridge distance ("300 m", "1.4 km", "0.2 mi", "500 ft") to meters, or 0 if
 * it can't be parsed
 */
uint32_t DistanceToMeters(std::string_view distance);

/**
 * Round to 5 m (below 100 m) or 10 m, to avoid a flickering display. Non-zero distances stay
 * non-zero, since 0 means no navigation
 */
uint32_t RoundDistance(uint32_t meters);

} // namespace gadget_bridge

/** Turn-by-turn navigation from the phone, to AS::navigation */
class GadgetBridgeNavigation
{
public:
    /// Navigation is ended if no instruction arrives for this long, e.g., when stopped
    static constexpr milliseconds kActiveTimeout = 1min;

    GadgetBridgeNavigation(os::TimerManager& timer_manager, ApplicationState& state);

    /** Handle "nav", i.e., an instruction or the end of navigation */
    void Handle(const JsonObject& json);

    /** The phone has disconnected, so it can't end the navigation anymore */
    void OnDisconnected();

private:
    void End();

    os::TimerManager& m_timer_manager;
    ApplicationState& m_state;

    os::TimerHandle m_active_timer;
};
