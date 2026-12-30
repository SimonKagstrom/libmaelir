#pragma once

#include "os_implementation.hh"

namespace os
{

/**
 * A non-recursive mutex, like std::mutex. Usable with std::scoped_lock etc.
 *
 * Use this instead of std::mutex (unavailable on Zephyr) and etl::mutex (a spinlock on Zephyr).
 */
class mutex
{
    // Defined by the port, either the kernel object itself or a handle to it
    detail::NativeMutex m_native;

public:
    mutex() noexcept
    {
        detail::InitMutex(m_native);
    }

    ~mutex()
    {
        detail::DestroyMutex(m_native);
    }

    mutex(const mutex&) = delete;
    mutex& operator=(const mutex&) = delete;

    void lock() noexcept
    {
        detail::LockMutex(m_native);
    }

    bool try_lock() noexcept
    {
        return detail::TryLockMutex(m_native);
    }

    void unlock() noexcept
    {
        detail::UnlockMutex(m_native);
    }
};

} // namespace os
