#include "timer_manager.hh"

#include "debug_assert.hh"

#include <algorithm>
#include <cstdio>

using namespace os;

constexpr auto kForever = milliseconds::max();

TimerHandle::TimerHandle(TimerManager& manager, uint8_t entry_index)
    : m_manager(&manager)
    , m_entry_index(entry_index)
{
    m_manager->EntryAt(m_entry_index).handle = this;
}

TimerHandle::TimerHandle(TimerHandle&& other) noexcept
{
    TakeFrom(other);
}

TimerHandle&
TimerHandle::operator=(TimerHandle&& other) noexcept
{
    if (this != &other)
    {
        Release();
        TakeFrom(other);
    }

    return *this;
}

milliseconds
TimerHandle::TimeLeft() const
{
    if (IsExpired())
    {
        return 0ms;
    }

    return m_manager->EntryAt(m_entry_index).timeout;
}

void
TimerHandle::TakeFrom(TimerHandle& other)
{
    m_manager = std::exchange(other.m_manager, nullptr);
    m_entry_index = std::exchange(other.m_entry_index, kNoEntry);

    if (!IsExpired())
    {
        m_manager->EntryAt(m_entry_index).handle = this;
    }
}

void
TimerHandle::Release()
{
    auto manager = std::exchange(m_manager, nullptr);
    auto entry_index = std::exchange(m_entry_index, kNoEntry);

    // The timer manager might be gone if the timer has expired
    if (entry_index != kNoEntry)
    {
        manager->ReleaseEntry(entry_index);
    }
}


TimerManager::TimerManager(IEventNotifier& notifier)
    : m_notifier(notifier)
    , m_last_expiery(os::GetTimeStamp())
{
}

TimerManager::~TimerManager()
{
    debug_assert(m_active_timers.none() && "TimerManager: timers still active on destruction");
}

uint8_t
TimerManager::FirstToExpire(const etl::bitset<kMaxTimers, uint32_t>& timers) const
{
    auto first = timers.find_first(true);
    debug_assert(first != timers.npos);

    for (auto index = timers.find_next(true, first + 1); index != timers.npos;
         index = timers.find_next(true, index + 1))
    {
        if (m_timers[index].timeout < m_timers[first].timeout)
        {
            first = index;
        }
    }

    return static_cast<uint8_t>(first);
}

TimerHandle
TimerManager::StartTimer(milliseconds timeout,
                         std::function<std::optional<milliseconds>()> on_timeout)
{
    auto used_timers = m_active_timers;
    used_timers |= m_pending_additions;

    if (used_timers.all())
    {
        printf("TimerManager: Out of timers (max %d), the timer is not started\n", kMaxTimers);
        return nullptr;
    }

    auto index = static_cast<uint8_t>(used_timers.find_first(false));

    // The lowest free index is used, so it's at most one past the end
    debug_assert(index <= m_timers.size());
    if (index == m_timers.size())
    {
        // Might reallocate, so Expire() doesn't keep references across callbacks
        m_timers.emplace_back();
    }

    if (m_in_expire)
    {
        // Starting the timer from the callback of another: Add to pending for later processing
        m_pending_additions[index] = true;
    }
    else
    {
        BumpTime();
        m_active_timers[index] = true;
    }

    auto& timer = m_timers[index];

    timer.timeout = timeout;
    timer.on_timeout = std::move(on_timeout);

    // Sets the handle of the entry
    return TimerHandle(*this, index);
}

milliseconds
TimerManager::ActivatePendingTimers(milliseconds next_wakeup)
{
    if (m_pending_additions.none())
    {
        return next_wakeup;
    }

    for (auto index = m_pending_additions.find_first(true); index != m_pending_additions.npos;
         index = m_pending_additions.find_next(true, index + 1))
    {
        const auto& timer = m_timers[index];

        next_wakeup = std::min(next_wakeup, timer.timeout);
    }
    m_active_timers |= m_pending_additions;
    m_pending_additions.reset();

    return next_wakeup;
}

void
TimerManager::ReleaseEntry(uint8_t index)
{
    auto& timer = m_timers[index];

    timer.handle = nullptr;

    if (m_in_expire)
    {
        // The callback might be running, and Expire() iterates the active timers. Release when
        // done with that
        m_pending_removals[index] = true;
        return;
    }

    // Outside Expire(), so the entry can be reused directly
    timer.on_timeout = nullptr;
    m_active_timers[index] = false;
}

void
TimerManager::RemoveDeletedTimers()
{
    for (auto index = m_pending_removals.find_first(true); index != m_pending_removals.npos;
         index = m_pending_removals.find_next(true, index + 1))
    {
        // Not running anymore, so release the captures
        m_timers[index].on_timeout = nullptr;
        m_active_timers[index] = false;
    }

    m_pending_removals.reset();
}

void
TimerManager::BumpTime()
{
    auto now = os::GetTimeStamp();
    auto delta = now - m_last_expiery;

    for (auto index = m_active_timers.find_first(true); index != m_active_timers.npos;
         index = m_active_timers.find_next(true, index + 1))
    {
        auto& timer = m_timers[index];

        timer.timeout -= std::min(delta, timer.timeout);
    }

    m_last_expiery = now;
}

std::optional<milliseconds>
TimerManager::Expire()
{
    m_in_expire = true;

    auto now = os::GetTimeStamp();
    auto delta = now - m_last_expiery;

    auto next_wakeup = kForever;

    // A copy, but timers started or released by the callbacks are pending until after the loop
    auto remaining_timers = m_active_timers;

    while (remaining_timers.any())
    {
        auto timer_index = FirstToExpire(remaining_timers);
        remaining_timers[timer_index] = false;

        if (!m_timers[timer_index].handle)
        {
            // Deleted or expired timer, ignore until deleted
            continue;
        }

        auto& timer_before = m_timers[timer_index];

        timer_before.timeout -= std::min(delta, timer_before.timeout);
        if (timer_before.timeout == 0ms)
        {
            // The callback can start new timers, which might reallocate m_timers. Move the
            // function out so that it isn't moved while running, and lookup the entry again
            auto on_timeout = std::move(timer_before.on_timeout);
            auto next = on_timeout();

            auto& timer = m_timers[timer_index];

            // Not freed until RemoveDeletedTimers(), even if released by the callback
            timer.on_timeout = std::move(on_timeout);

            // Wake up the task if something expires
            m_notifier.Notify();

            if (next)
            {
                // Periodic timer: Set the next timeout
                timer.timeout = *next;
            }
            else if (timer.handle)
            {
                // Expired, so detach the handle unless it was released by the callback
                timer.handle->m_entry_index = TimerHandle::kNoEntry;
                ReleaseEntry(timer_index);
            }
        }

        // Update the wakeup time if this is a valid (non-expired, non-deleted) timer
        const auto& timer = m_timers[timer_index];
        if (timer.handle && timer.timeout < next_wakeup)
        {
            next_wakeup = timer.timeout;
        }
    }

    next_wakeup = ActivatePendingTimers(next_wakeup);

    RemoveDeletedTimers();

    m_last_expiery = now;
    m_in_expire = false;

    if (next_wakeup == kForever)
    {
        return std::nullopt;
    }

    return next_wakeup;
}
