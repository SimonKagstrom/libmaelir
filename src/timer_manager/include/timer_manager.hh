#pragma once

#include "event_notifier.hh"
#include "time.hh"

#include <cstddef>
#include <cstdint>
#include <etl/bitset.h>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace os
{

constexpr auto kMaxTimers = 32;

class TimerManager;

/**
 * @brief A handle to a started timer, which is cancelled when the handle is released
 *
 * Used as a (unique) pointer, i.e., released by assigning nullptr, and tested with if (handle).
 * Empty when default-constructed, moved-from or released, but not when the timer has expired.
 *
 * Only for the thread which owns the timer manager. The timer manager must outlive active timers.
 */
class TimerHandle
{
public:
    friend class TimerManager;

    TimerHandle() = default;

    // Implicit, to allow handle = nullptr
    TimerHandle(std::nullptr_t)
    {
    }

    TimerHandle(TimerHandle&& other) noexcept;
    TimerHandle& operator=(TimerHandle&& other) noexcept;

    TimerHandle(const TimerHandle&) = delete;
    TimerHandle& operator=(const TimerHandle&) = delete;

    ~TimerHandle()
    {
        Release();
    }

    /// True if a single-shot timer has run, or if the handle is empty
    bool IsExpired() const
    {
        return m_entry_index == kNoEntry;
    }

    milliseconds TimeLeft() const;

    explicit operator bool() const
    {
        return m_manager != nullptr;
    }

    bool operator==(std::nullptr_t) const
    {
        return m_manager == nullptr;
    }

    const TimerHandle* operator->() const
    {
        return this;
    }

private:
    static constexpr uint8_t kNoEntry = 0xff;

    // Only returned directly (without a move), since the timer manager refers to the handle
    TimerHandle(TimerManager& manager, uint8_t entry_index);

    // Take over the timer from the other handle. This must be empty
    void TakeFrom(TimerHandle& other);

    void Release();

    // Null if empty
    TimerManager* m_manager {nullptr};
    uint8_t m_entry_index {kNoEntry};
};

class TimerManager
{
public:
    friend class TimerHandle;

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
    struct Entry
    {
        std::function<std::optional<milliseconds>()> on_timeout;
        milliseconds timeout;
        // Updated by the handle when it's moved. Null when released or expired
        TimerHandle* handle;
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
