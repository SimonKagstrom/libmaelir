#pragma once

#include <array>
#include <cstdint>

/**
 * @brief Counts per local hour over a day, e.g., wakeups or seconds, for debugging
 *
 * Double buffered: one day is collected while the last complete one is read.
 */
class IHourlyHistogram
{
public:
    static constexpr uint32_t kHours = 24;

    struct Day
    {
        /// The counts per local hour, i.e., [12] is 12:00-12:59
        std::array<uint32_t, kHours> counts {};
        /// False while the first day is collected
        bool complete {false};
    };

    virtual ~IHourlyHistogram() = default;

    /**
     * @brief Start collecting from the next whole hour. Starts over if called again
     *
     * @param local_seconds the local time now, in seconds since the epoch
     */
    virtual void Enable(uint32_t local_seconds) = 0;

    /**
     * @brief Add to the current local hour. Does nothing until enabled
     *
     * @param count the amount to add, e.g., 1 for an event or the seconds of an activity
     */
    virtual void Add(uint32_t count = 1) = 0;

    /**
     * @brief Get the last complete day
     *
     * @return the last complete day, or the one being collected until there is one
     */
    virtual Day Read() const = 0;
};
