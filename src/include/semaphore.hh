#pragma once

#include "event_notifier.hh"
#include "os_implementation.hh"
#include "time.hh"

#include <memory>
#include <semaphore>

namespace os
{

// From std::semaphore
template <ptrdiff_t least_max_value = INT32_MAX>
class counting_semaphore : public IEventNotifier
{
    // Defined by the port, either the kernel object itself or a handle to it
    detail::NativeSemaphore m_native;

public:
    explicit counting_semaphore(ptrdiff_t desired) noexcept
    {
        detail::InitSemaphore(m_native, desired, least_max_value);
    }

    ~counting_semaphore()
    {
        detail::DestroySemaphore(m_native);
    }

    counting_semaphore(const counting_semaphore&) = delete;
    counting_semaphore& operator=(const counting_semaphore&) = delete;

    void release(ptrdiff_t update = 1) noexcept
    {
        detail::ReleaseSemaphore(m_native, update);
    }

    // Return true if a higher prio task was awoken. Always inlined, since the caller might have to
    // be in internal memory (IRAM on ESP32), where a separate function wouldn't be
    [[gnu::always_inline]] bool release_from_isr(ptrdiff_t update = 1) noexcept
    {
        return detail::ReleaseSemaphoreFromIsr(m_native, update);
    }

    void acquire() noexcept
    {
        detail::AcquireSemaphore(m_native);
    }

    bool try_acquire() noexcept
    {
        return detail::TryAcquireSemaphore(m_native);
    }

    template <typename _Rep, typename _Period>
    bool try_acquire_for(const std::chrono::duration<_Rep, _Period>& rtime)
    {
        return try_acquire_for_ms(rtime);
    }

    bool try_acquire_for_ms(const milliseconds rtime)
    {
        return detail::TryAcquireSemaphoreFor(m_native, rtime);
    }

    void Notify() final
    {
        release();
    }

    bool NotifyFromIsr() final
    {
        return release_from_isr();
    }
};

using binary_semaphore = counting_semaphore<1>;

} // namespace os
