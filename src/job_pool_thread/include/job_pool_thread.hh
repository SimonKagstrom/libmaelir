#pragma once

#include "base_thread.hh"
#include "pooled_thread_base.hh"

#include <etl/bitset.h>
#include <vector>

class JobPoolThread : public os::BaseThread
{
public:
    friend class PooledThreadBase;

    JobPoolThread();

    void OnStartup() final;
    std::optional<milliseconds> OnActivation() final;

    void AttachPooledThread(std::unique_ptr<PooledThreadBase> thread);

private:
    static constexpr auto kMaxThreads = 32;

    struct ThreadData
    {
        std::unique_ptr<PooledThreadBase> thread;
        os::TimerHandle wakeup_handle;
    };

    // Returns true if a higher priority task was woken (only from an ISR)
    bool WakeupPooledThread(const PooledThreadBase* thread, bool from_isr);
    // On thread exit
    void RemoveThread(PooledThreadBase* thread);

    void CleanupRemovedThreads();

    void DetachThreadFromLists(PooledThreadBase* thread);

    etl::bitset<kMaxThreads, uint32_t> m_free_thread_ids;
    // Indexed by thread id. Grows on attach, with free ids reused lowest first
    std::vector<ThreadData> m_threads;
    std::vector<PooledThreadBase*> m_ready_threads;

    std::vector<PooledThreadBase*> m_removed_threads;

    std::atomic<uint32_t> m_ready_mask;
};
