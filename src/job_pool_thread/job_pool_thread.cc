#include "job_pool_thread.hh"

#include "debug_assert.hh"

#include <ranges>

// Contains the implementation of both JobPoolThread and PooledThreadBase
JobPoolThread::JobPoolThread()
{
    m_free_thread_ids.set();
}

void
JobPoolThread::OnStartup()
{
    // If something was removed before start
    CleanupRemovedThreads();

    for (auto thread : m_ready_threads)
    {
        thread->OnStartup();
    }
}

std::optional<milliseconds>
JobPoolThread::OnActivation()
{
    std::optional<milliseconds> out;

    // Basically if a thread was removed in OnStartup() - but be sure
    CleanupRemovedThreads();

    auto woken = m_ready_mask.load();
    etl::bitset<kMaxThreads, uint32_t> woken_bits {woken};

    // If something was added to the mask after the load above, it will be handled the next round
    for (auto index = woken_bits.find_first(true); index != woken_bits.npos;
         index = woken_bits.find_next(true, index + 1))
    {
        if (auto thread = m_threads[index].thread.get(); thread)
        {
            m_ready_threads.push_back(thread);
        }
        else
        {
            // This should be very unlikely
            printf("Thread %u has been removed (?), not making ready\n", (unsigned)index);
        }

        m_ready_mask &= ~(1u << index);
    }

    auto ready = m_ready_threads;
    m_ready_threads.clear();

    for (auto thread : ready)
    {
        if (thread->m_detached)
        {
            // Will be removed
            continue;
        }
        auto result = thread->RunLoop();
        auto& wakeup_handle = m_threads[thread->m_thread_id].wakeup_handle;

        if (result)
        {
            // Timeout value (or 0ms, which is also handled the same way)
            wakeup_handle = StartTimer(*result, [this, thread]() {
                WakeupPooledThread(thread, false);

                return std::nullopt;
            });
        }
        else
        {
            // Wait for events only, so cancel any timeout from an earlier activation
            wakeup_handle = nullptr;
        }
    }

    // Cleanup threads removed during activation
    CleanupRemovedThreads();

    return out;
}

void
JobPoolThread::AttachPooledThread(std::unique_ptr<PooledThreadBase> thread)
{
    auto index = m_free_thread_ids.find_first(true);
    assert(index != m_free_thread_ids.npos);

    m_free_thread_ids[index] = false;

    // The lowest free id is used, so it's at most one past the end
    debug_assert(index <= m_threads.size());
    if (index == m_threads.size())
    {
        m_threads.emplace_back();
    }

    // The id before the job pool thread, since a set job pool thread means that it can be woken
    thread->m_thread_id = static_cast<uint8_t>(index);
    thread->m_job_pool_thread = this;

    m_ready_threads.push_back(thread.get());
    m_threads[index] = {std::move(thread), nullptr};
}

// Context: Another thread, or even an interrupt
bool
JobPoolThread::WakeupPooledThread(const PooledThreadBase* thread, bool from_isr)
{
    debug_assert(thread->m_thread_id != 255);
    m_ready_mask |= (1u << thread->m_thread_id);

    if (from_isr)
    {
        return AwakeFromIsr();
    }

    Awake();

    return false;
}

void
JobPoolThread::RemoveThread(PooledThreadBase* thread)
{
    m_removed_threads.push_back(thread);
}

void
JobPoolThread::CleanupRemovedThreads()
{
    for (auto thread : m_removed_threads)
    {
        DetachThreadFromLists(thread);
    }
    m_removed_threads.clear();
}

void
JobPoolThread::DetachThreadFromLists(PooledThreadBase* thread)
{
    m_ready_threads.erase(std::remove(m_ready_threads.begin(), m_ready_threads.end(), thread),
                          m_ready_threads.end());
    auto index = thread->m_thread_id;

    debug_assert(index != 255);

    m_threads[index] = {nullptr, nullptr};
    m_free_thread_ids[index] = true;
}


// The base class for a pooled thread

PooledThreadBase::PooledThreadBase()
    : m_timer_manager(*this)
{
}

void
PooledThreadBase::Awake()
{
    auto job_pool_thread = m_job_pool_thread.load();

    // Not yet attached, e.g., notified by an application state listener before that. Nothing to
    // do, since the thread is run when attached anyway
    if (job_pool_thread == nullptr)
    {
        return;
    }

    job_pool_thread->WakeupPooledThread(this, false);
}

bool
PooledThreadBase::AwakeFromIsr()
{
    auto job_pool_thread = m_job_pool_thread.load();

    if (job_pool_thread == nullptr)
    {
        return false;
    }

    return job_pool_thread->WakeupPooledThread(this, true);
}

std::optional<milliseconds>
PooledThreadBase::RunLoop()
{
    auto thread_wakeup = OnActivation();
    auto timer_expiration = m_timer_manager.Expire();

    return os::SelectWakeup(thread_wakeup, timer_expiration);
}

void
PooledThreadBase::Stop()
{
    auto job_pool_thread = m_job_pool_thread.load();
    debug_assert(job_pool_thread);

    m_detached = true;
    job_pool_thread->RemoveThread(this);
}

// Context: Another thread potentially
void
PooledThreadBase::Notify()
{
    Awake();
}

// Context: Interrupt
bool
PooledThreadBase::NotifyFromIsr()
{
    auto job_pool_thread = m_job_pool_thread.load();

    // Not yet attached
    if (job_pool_thread == nullptr)
    {
        return false;
    }

    return job_pool_thread->WakeupPooledThread(this, true);
}
