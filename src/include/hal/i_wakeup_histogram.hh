#pragma once

#include <array>
#include <cstdint>

namespace hal
{

/**
 * @brief Counts the CPU wakeups per local hour over a day, for debugging the power use
 *
 * Double buffered: one day is collected while the last complete one is read.
 */
class IWakeupHistogram
{
public:
    static constexpr uint32_t kHours = 24;

    /**
     * @brief The singleton, a debug feature
     *
     * Defined by the port library, e.g., wakeup_histogram_zephyr, which must be linked if this
     * is used.
     */
    static IWakeupHistogram& Instance();

    struct Day
    {
        /// The wakeups per local hour, i.e., [12] is 12:00-12:59
        std::array<uint32_t, kHours> wakeups {};
        /// False while the first day is collected
        bool complete {false};
    };

    virtual ~IWakeupHistogram() = default;

    /**
     * @brief Start collecting from the next whole hour. Starts over if called again
     *
     * @param local_seconds the local time now, in seconds since the epoch
     */
    virtual void Enable(uint32_t local_seconds) = 0;

    /**
     * @brief Get the last complete day
     *
     * @return the last complete day, or the one being collected until there is one
     */
    virtual Day Read() const = 0;
};

} // namespace hal
