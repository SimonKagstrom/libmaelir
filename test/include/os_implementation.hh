#pragma once

#include "thread_parameters.hh"
#include "time.hh"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <mutex>
#include <trompeloeil/mock.hpp>
#include <vector>

namespace os
{

class MockThread
{
public:
    MAKE_MOCK0(Awake, void());
    MAKE_MOCK0(Suspend, void());
};

using ThreadHandle = MockThread*;

class MockKernel
{
public:
    MAKE_MOCK1(OnThreadStart, void(ThreadHandle));
    MAKE_MOCK0(ResetDevice, void());
};

namespace detail
{
template <typename T>
using mem_unique_ptr = std::unique_ptr<T, void (*)(T*)>;

using NativeMutex = std::mutex;

struct NativeSemaphore
{
    int value {0};
    int max {0};
    std::vector<ThreadHandle> waiting_threads;
};

ThreadHandle GetCurrentThread();

void AwakeThread(ThreadHandle thread);

void SuspendThread(ThreadHandle thread);

ThreadHandle StartThread(const char* name,
                         ThreadCore core,
                         ThreadPriority priority,
                         uint32_t stack_size,
                         const std::function<void()>& thread_loop);

void WaitThreadExit(ThreadHandle thread);


// Unit test only
void SetCurrentThread(ThreadHandle thread);
std::shared_ptr<MockKernel> GetKernelMock();

// Emulated interrupt context, to check that only ISR-safe calls are made from interrupts
void SetInterruptContext(bool in_interrupt);
bool InInterruptContext();
// The number of non-ISR-safe calls made in interrupt context (should be 0)
unsigned& NonIsrCallsInInterruptContext();


inline void
InitMutex(NativeMutex& mutex [[maybe_unused]])
{
}

inline void
DestroyMutex(NativeMutex& mutex [[maybe_unused]])
{
}

inline void
LockMutex(NativeMutex& mutex)
{
    mutex.lock();
}

inline bool
TryLockMutex(NativeMutex& mutex)
{
    return mutex.try_lock();
}

inline void
UnlockMutex(NativeMutex& mutex)
{
    mutex.unlock();
}


inline void
InitSemaphore(NativeSemaphore& semaphore, ptrdiff_t desired, ptrdiff_t max)
{
    semaphore.value = static_cast<int>(desired);
    semaphore.max = static_cast<int>(max);
}

inline void
DestroySemaphore(NativeSemaphore& semaphore [[maybe_unused]])
{
}

inline bool
ReleaseSemaphoreFromIsr(NativeSemaphore& semaphore, ptrdiff_t update)
{
    semaphore.value = std::clamp(semaphore.value + static_cast<int>(update), 0, semaphore.max);

    for (auto thread : semaphore.waiting_threads)
    {
        AwakeThread(thread);
    }
    semaphore.waiting_threads.clear();

    return false;
}

inline void
ReleaseSemaphore(NativeSemaphore& semaphore, ptrdiff_t update)
{
    // Like xSemaphoreGive(), not allowed from interrupts
    if (InInterruptContext())
    {
        NonIsrCallsInInterruptContext()++;
    }

    ReleaseSemaphoreFromIsr(semaphore, update);
}

inline bool
TryAcquireSemaphore(NativeSemaphore& semaphore)
{
    if (semaphore.value == 0)
    {
        return false;
    }
    semaphore.value--;

    return true;
}

inline void
AcquireSemaphore(NativeSemaphore& semaphore)
{
    if (!TryAcquireSemaphore(semaphore))
    {
        auto thread = GetCurrentThread();

        SuspendThread(thread);
        semaphore.waiting_threads.push_back(thread);
    }
}

inline bool
TryAcquireSemaphoreFor(NativeSemaphore& semaphore, milliseconds time [[maybe_unused]])
{
    if (TryAcquireSemaphore(semaphore))
    {
        return true;
    }
    SuspendThread(GetCurrentThread());

    return false;
}

template <typename T>
inline mem_unique_ptr<T>
AllocFastMem(unsigned alignment [[maybe_unused]])
{
    const size_t alloc_alignment = alignment > alignof(T) ? alignment : alignof(T);
    auto deleter = +[](T* ptr) {
        if (ptr != nullptr)
        {
            ptr->~T();
            std::free(ptr);
        }
    };

    void* raw_ptr = nullptr;
    if (posix_memalign(&raw_ptr, alloc_alignment, sizeof(T)) != 0)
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
    // Same on Qt
    return detail::AllocFastMem<T>(alignment);
}


} // namespace detail

} // namespace os
