#pragma once

#include <cstdint>
#include <optional>

namespace hal
{

/**
 * @brief Measures the voltage at a single pin
 */
class IVoltmeter
{
public:
    virtual ~IVoltmeter() = default;

    /**
     * @brief Measure the voltage, blocking until the conversion is done
     *
     * The conversion is short (microseconds), so this is fine to call from a pooled thread.
     *
     * @return the voltage at the pin in millivolts, or std::nullopt if the conversion failed
     */
    virtual std::optional<uint32_t> ReadMillivolts() = 0;
};

} // namespace hal
