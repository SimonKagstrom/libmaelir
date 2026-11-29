#pragma once

// The FreeRTOS headers, and the platform parts (task creation, memory), come from the platform
#include "freertos_port.hh"
#include "thread_parameters.hh"

#include <cstddef>
#include <functional>
#include <memory>
#include <new>

namespace os
{

template <typename T>
using mem_unique_ptr = std::unique_ptr<T, void (*)(T*)>;

}

namespace os::detail
{

struct ThreadContext
{
    struct Data
    {
        std::function<void()> m_thread_loop;
    };

    TaskHandle_t m_task;

    Data* m_private_data;
};

} // namespace os::detail

namespace os
{
using ThreadHandle = detail::ThreadContext*;

namespace detail
{

inline ThreadHandle
GetCurrentThread()
{
    // Get the current FreeRTOS task handle
    TaskHandle_t handle = xTaskGetCurrentTaskHandle();

    // Calculate the ThreadContext pointer using the offset of m_task
    auto context_ptr =
        reinterpret_cast<char*>(handle) - offsetof(os::detail::ThreadContext, m_task);
    return reinterpret_cast<ThreadHandle>(context_ptr);
}

ThreadHandle StartThread(const char* name,
                         ThreadCore core,
                         ThreadPriority priority,
                         uint32_t stack_size,
                         const std::function<void()>& thread_loop);


inline void
AwakeThread(ThreadHandle thread)
{
    vTaskResume(thread->m_task);
}

inline void
SuspendThread(ThreadHandle thread)
{
    vTaskSuspend(thread->m_task);
}

void WaitThreadExit(ThreadHandle thread);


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
