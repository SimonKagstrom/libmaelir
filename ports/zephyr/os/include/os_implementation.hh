#pragma once

#include "thread_parameters.hh"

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
