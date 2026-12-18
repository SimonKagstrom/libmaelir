#pragma once

#include "application_state.hh"
#include "gadget_bridge_sender.hh"
#include "json_object.hh"

#include <optional>
#include <string_view>

namespace gadget_bridge
{

/** Simplify an OpenWeatherMap condition code, as in version 1 weather */
WeatherCondition OwmCodeToCondition(uint32_t code);

/** Simplify a Gadgetbridge condition code (OpenWeatherMap code index), as in version 2 */
WeatherCondition GadgetbridgeCodeToCondition(uint8_t code);

/**
 * Decode the base64 binary data ("d") of version 2 weather, or nullopt if broken.
 *
 * Sets the measurements, but not e.g., the location, valid or updated. Forecasts after
 * them are ignored.
 */
std::optional<Weather> DecodeWeatherV2(std::string_view data);

} // namespace gadget_bridge

/** The weather from the phone, to AS::weather */
class GadgetBridgeWeather
{
public:
    GadgetBridgeWeather(ApplicationState& state, GadgetBridgeSender& sender);

    /** Handle "weather", version 1 or 2 */
    void Handle(const JsonObject& json);

    /** Ask for version 2 weather, e.g., on connect */
    void Request();

private:
    ApplicationState& m_state;
    GadgetBridgeSender& m_sender;
};
