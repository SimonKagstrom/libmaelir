#pragma once

#include "event_notifier.hh"
#include "time.hh"

#include <etl/bitset.h>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace os
{

constexpr auto kMaxTimers = 32;

class ITimer
{
public:
    virtual ~ITimer() = default;

    virtual bool IsExpired() const = 0;

    virtual milliseconds TimeLeft() const = 0;
};

using TimerHandle = std::unique_ptr<ITimer>;

class TimerManager
{
public:
    explicit TimerManager(IEventNotifier& notifier);

    ~TimerManager();

    /**
     * @brief Start a timer
     *
     * Single-shot timers return std::nullopt from the timeout function, periodic timers
     * return the next timeout.
     *
     * @param timeout the timeout of the timer
     * @param on_timeout the function to call when the timer expires
     * @return A handle to the timer, or nullptr if all kMaxTimers timers are in use. Releasing
     * the handle will cancel the timer
     */
    TimerHandle StartTimer(
        milliseconds timeout,
        std::function<std::optional<milliseconds>()> on_timeout = []() { return std::nullopt; });

    /**
     * @brief Defer the execution of a function to the next Expire(), i.e., a timer without timeout
     *
     * @param deferred_job the function to execute. As for timers, return std::nullopt to run once
     * @return A handle to the job, see StartTimer(). Releasing the handle will cancel the job
     */
    TimerHandle Defer(std::function<std::optional<milliseconds>()> deferred_job)
    {
        return StartTimer(0ms, std::move(deferred_job));
    }

    std::optional<milliseconds> Expire();

private:
    class TimerImpl;

    struct Entry
    {
        std::function<std::optional<milliseconds>()> on_timeout;
        milliseconds timeout;
        TimerImpl* cookie;
    };

    Entry& EntryAt(uint8_t index)
    {
        return m_timers[index];
    }

    void BumpTime();

    // Called when a timer handle is released, or a single-shot timer has expired
    void ReleaseEntry(uint8_t index);

    // The index of the timer with the shortest timeout. At least one must be set in timers
    uint8_t FirstToExpire(const etl::bitset<kMaxTimers, uint32_t>& timers) const;
    milliseconds ActivatePendingTimers(milliseconds next_wakeup);
    void RemoveDeletedTimers();

    // Grows on demand. Free entries are reused lowest index first, so it stays at the maximum
    // number of timers used at the same time
    std::vector<Entry> m_timers;

    IEventNotifier& m_notifier;
    milliseconds m_last_expiery;

    // Indices in m_timers. Entries which are neither active nor pending additions are free
    etl::bitset<kMaxTimers, uint32_t> m_active_timers;
    etl::bitset<kMaxTimers, uint32_t> m_pending_removals;
    etl::bitset<kMaxTimers, uint32_t> m_pending_additions;
    bool m_in_expire {false};
};

}; // namespace os
