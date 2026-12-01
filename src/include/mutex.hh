#pragma once

namespace os
{

/**
 * A non-recursive mutex, like std::mutex. Usable with std::scoped_lock etc.
 *
 * Use this instead of std::mutex (unavailable on Zephyr) and etl::mutex (a spinlock on Zephyr).
 */
class mutex
{
    // Owned by the port. On FreeRTOS, the semaphore handle itself
    void* m_handle;

public:
    mutex() noexcept;

    ~mutex();

    mutex(const mutex&) = delete;
    mutex& operator=(const mutex&) = delete;

    void lock() noexcept;

    bool try_lock() noexcept;

    void unlock() noexcept;
};

} // namespace os
