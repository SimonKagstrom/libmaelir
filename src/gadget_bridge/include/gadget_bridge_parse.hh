#pragma once

#include "json_object.hh"
#include "messages.hh"

#include <optional>
#include <string>
#include <string_view>

namespace gadget_bridge
{

/** Parse a GB({...}) line, or nullopt if it's not a (valid) GB message */
std::optional<JsonObject> ParseLine(std::string_view line);

/**
 * Parse the time line Gadgetbridge sends on connect, e.g.,
 * "\x10setTime(1729771234);E.setTimeZone(2.0);...", or nullopt if it's not one
 */
std::optional<MSG::network_time> ParseSetTime(std::string_view line);

/** A string field, or empty if missing or of another type */
std::string GetString(const JsonObject& json, std::string_view key);

} // namespace gadget_bridge
