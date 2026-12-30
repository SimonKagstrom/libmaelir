#pragma once

// The FreeRTOS headers, and the platform parts (task creation, memory), come from the platform
#include "freertos_port.hh"
#include "thread_parameters.hh"
#include "time.hh"

#include <cassert>
#include <cstddef>
#include <functional>
#include <memory>
#include <new>
#include <type_traits>

namespace os
{

template <typename T>
using mem_unique_ptr = std::unique_ptr<T, void (*)(T*)>;

}

namespace os::detail
{

// Handles, and not StaticSemaphore_t, since the owner might be in external memory. The semaphores
// must be in internal memory, to be usable from ISRs when the cache is disabled
using NativeMutex = SemaphoreHandle_t;
using NativeSemaphore = SemaphoreHandle_t;

struct ThreadContext
{
    // The task is created statically in m_tcb, so the task handle is also the context
    StaticTask_t m_tcb;
    StaticSemaphore_t m_exited_buffer;
    SemaphoreHandle_t m_exited;
    StackType_t* m_stack;
    std::function<void()>* m_thread_loop;
};

// For the handle to context conversion
static_assert(std::is_standard_layout_v<ThreadContext>);

inline TaskHandle_t
GetTask(ThreadContext* thread)
{
    return reinterpret_cast<TaskHandle_t>(&thread->m_tcb);
}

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
    return reinterpret_cast<ThreadHandle>(xTaskGetCurrentTaskHandle());
}

ThreadHandle StartThread(const char* name,
                         ThreadCore core,
                         ThreadPriority priority,
                         uint32_t stack_size,
                         const std::function<void()>& thread_loop);


inline void
AwakeThread(ThreadHandle thread)
{
    vTaskResume(GetTask(thread));
}

inline void
SuspendThread(ThreadHandle thread)
{
    vTaskSuspend(GetTask(thread));
}

void WaitThreadExit(ThreadHandle thread);


// A FreeRTOS mutex has priority inheritance. Not usable from ISRs
inline void
InitMutex(NativeMutex& mutex)
{
    mutex = xSemaphoreCreateMutex();
    assert(mutex);
}

inline void
DestroyMutex(NativeMutex& mutex)
{
    vSemaphoreDelete(mutex);
}

inline void
LockMutex(NativeMutex& mutex)
{
    xSemaphoreTake(mutex, portMAX_DELAY);
}

inline bool
TryLockMutex(NativeMutex& mutex)
{
    return xSemaphoreTake(mutex, 0) == pdTRUE;
}

inline void
UnlockMutex(NativeMutex& mutex)
{
    xSemaphoreGive(mutex);
}


inline void
InitSemaphore(NativeSemaphore& semaphore, ptrdiff_t desired, ptrdiff_t max)
{
    // From the FreeRTOS heap, i.e., internal memory
    semaphore = xSemaphoreCreateCounting(max, desired);
    assert(semaphore);
}

inline void
DestroySemaphore(NativeSemaphore& semaphore)
{
    vSemaphoreDelete(semaphore);
}

inline void
ReleaseSemaphore(NativeSemaphore& semaphore, ptrdiff_t update [[maybe_unused]])
{
    xSemaphoreGive(semaphore);
}

// Not inline, since it must be in internal memory (IRAM)
bool ReleaseSemaphoreFromIsr(NativeSemaphore& semaphore, ptrdiff_t update);

inline void
AcquireSemaphore(NativeSemaphore& semaphore)
{
    xSemaphoreTake(semaphore, portMAX_DELAY);
}

inline bool
TryAcquireSemaphore(NativeSemaphore& semaphore)
{
    return xSemaphoreTake(semaphore, 0) == pdTRUE;
}

inline bool
TryAcquireSemaphoreFor(NativeSemaphore& semaphore, milliseconds time)
{
    return xSemaphoreTake(semaphore, time.count() / portTICK_PERIOD_MS) == pdTRUE;
}


template <typename T>
inline mem_unique_ptr<T>
AllocPortMem(size_t alignment, void* (*alloc)(size_t alignment, size_t size))
{
    const size_t alloc_alignment = alignment > alignof(T) ? alignment : alignof(T);
    void* raw_ptr = alloc(alloc_alignment, sizeof(T));
    auto deleter = +[](T* ptr) {
        if (ptr != nullptr)
        {
            ptr->~T();
            freertos_port::FreeMem(ptr);
        }
    };

    if (raw_ptr == nullptr)
    {
        return mem_unique_ptr<T>(nullptr, deleter);
    }

    auto* object = new (raw_ptr) T();
    return mem_unique_ptr<T>(object, deleter);
}


template <typename T>
inline mem_unique_ptr<T>
AllocFastMem(unsigned alignment)
{
    return AllocPortMem<T>(alignment, freertos_port::AllocFastMem);
}

template <typename T>
inline mem_unique_ptr<T>
AllocSlowMem(unsigned alignment)
{
    return AllocPortMem<T>(alignment, freertos_port::AllocSlowMem);
}

} // namespace detail

} // namespace os
