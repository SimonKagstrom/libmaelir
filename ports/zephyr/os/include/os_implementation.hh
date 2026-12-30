#pragma once

#include "thread_parameters.hh"
#include "time.hh"

#include <cstddef>
#include <functional>
#include <memory>
#include <new>
#include <type_traits>
#include <zephyr/kernel.h>

namespace os
{

template <typename T>
using mem_unique_ptr = std::unique_ptr<T, void (*)(T*)>;

}

namespace os::detail
{

// Stored directly in os::mutex and os::counting_semaphore
using NativeMutex = struct k_mutex;
using NativeSemaphore = struct k_sem;

struct ThreadContext
{
    // First, so that k_current_get() is also the context
    struct k_thread m_thread;
    k_thread_stack_t* m_stack;
    std::function<void()>* m_thread_loop;
};

// For the handle to context conversion
static_assert(std::is_standard_layout_v<ThreadContext>);

} // namespace os::detail

namespace os
{
using ThreadHandle = detail::ThreadContext*;

namespace detail
{

/// @brief Get the current thread. Only valid in threads created with StartThread
inline ThreadHandle
GetCurrentThread()
{
    return reinterpret_cast<ThreadHandle>(k_current_get());
}

ThreadHandle StartThread(const char* name,
                         ThreadCore core,
                         ThreadPriority priority,
                         uint32_t stack_size,
                         const std::function<void()>& thread_loop);


inline void
AwakeThread(ThreadHandle thread)
{
    k_thread_resume(&thread->m_thread);
}

inline void
SuspendThread(ThreadHandle thread)
{
    k_thread_suspend(&thread->m_thread);
}

void WaitThreadExit(ThreadHandle thread);


// k_mutex has priority inheritance. It's recursive, which is fine for a non-recursive API
inline void
InitMutex(NativeMutex& mutex)
{
    k_mutex_init(&mutex);
}

inline void
DestroyMutex(NativeMutex& mutex [[maybe_unused]])
{
}

inline void
LockMutex(NativeMutex& mutex)
{
    k_mutex_lock(&mutex, K_FOREVER);
}

inline bool
TryLockMutex(NativeMutex& mutex)
{
    return k_mutex_lock(&mutex, K_NO_WAIT) == 0;
}

inline void
UnlockMutex(NativeMutex& mutex)
{
    k_mutex_unlock(&mutex);
}


inline void
InitSemaphore(NativeSemaphore& semaphore, ptrdiff_t desired, ptrdiff_t max)
{
    k_sem_init(&semaphore, desired, max);
}

inline void
DestroySemaphore(NativeSemaphore& semaphore [[maybe_unused]])
{
}

inline void
ReleaseSemaphore(NativeSemaphore& semaphore, ptrdiff_t update)
{
    for (auto i = 0; i < update; i++)
    {
        k_sem_give(&semaphore);
    }
}

inline bool
ReleaseSemaphoreFromIsr(NativeSemaphore& semaphore, ptrdiff_t update)
{
    ReleaseSemaphore(semaphore, update);

    // Zephyr reschedules on interrupt exit by itself
    return false;
}

inline void
AcquireSemaphore(NativeSemaphore& semaphore)
{
    k_sem_take(&semaphore, K_FOREVER);
}

inline bool
TryAcquireSemaphore(NativeSemaphore& semaphore)
{
    return k_sem_take(&semaphore, K_NO_WAIT) == 0;
}

inline bool
TryAcquireSemaphoreFor(NativeSemaphore& semaphore, milliseconds time)
{
    return k_sem_take(&semaphore, K_MSEC(time.count())) == 0;
}


template <typename T>
inline mem_unique_ptr<T>
AllocFastMem(unsigned alignment)
{
    const size_t alloc_alignment = alignment > alignof(T) ? alignment : alignof(T);
    auto deleter = +[](T* ptr) {
        if (ptr != nullptr)
        {
            ptr->~T();
            k_free(ptr);
        }
    };

    void* raw_ptr = k_aligned_alloc(alloc_alignment, sizeof(T));
    if (raw_ptr == nullptr)
    {
        return mem_unique_ptr<T>(nullptr, deleter);
    }

    auto* object = new (raw_ptr) T();
    return mem_unique_ptr<T>(object, deleter);
}

template <typename T>
inline mem_unique_ptr<T>
AllocSlowMem(unsigned alignment)
{
    // No external RAM
    return AllocFastMem<T>(alignment);
}

} // namespace detail

} // namespace os
