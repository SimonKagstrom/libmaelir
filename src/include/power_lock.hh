#pragma once

#include "debug_assert.hh"
#include "hal/i_power_control.hh"
#include "mutex.hh"

#include <cstdint>
#include <memory>
#include <mutex>

namespace detail
{

template <typename T>
class PowerReleaser
{
public:
    virtual void Release() noexcept = 0;

protected:
    ~PowerReleaser() = default;
};

/// unique_ptr deleter which releases the power lock instead of freeing memory
template <typename T>
class PowerUnlocker
{
public:
    PowerUnlocker() noexcept = default;

    explicit PowerUnlocker(PowerReleaser<T>* owner) noexcept
        : m_owner(owner)
    {
    }

    void operator()(T*) const noexcept
    {
        m_owner->Release();
    }

private:
    PowerReleaser<T>* m_owner {nullptr};
};

/// A single holder at a time, no locking
class UniquePowerPolicy
{
public:
    template <typename Resume>
    void Acquire(Resume resume)
    {
        debug_assert(!m_held);
        m_held = true;
        resume();
    }

    template <typename Suspend>
    void Release(Suspend suspend) noexcept
    {
        m_held = false;
        suspend();
    }

private:
    bool m_held {false};
};

/// Reference counted, thread safe
class SharedPowerPolicy
{
public:
    template <typename Resume>
    void Acquire(Resume resume)
    {
        std::lock_guard lock(m_mutex);

        if (m_count++ == 0)
        {
            resume();
        }
    }

    template <typename Suspend>
    void Release(Suspend suspend) noexcept
    {
        std::lock_guard lock(m_mutex);

        if (--m_count == 0)
        {
            suspend();
        }
    }

private:
    os::mutex m_mutex;
    uint32_t m_count {0};
};

} // namespace detail

/**
 * @brief Keeps the object resumed while held. Gives access to T, but not to Suspend()/Resume().
 *
 * The same type regardless of the lock policy. No allocation: it points to the object.
 */
template <typename T>
using PowerLockHandle = std::unique_ptr<T, detail::PowerUnlocker<T>>;

/**
 * @brief Power control of a HAL object via RAII handles.
 *
 * Lock() resumes the object and returns a handle. The object is suspended when the handle (or,
 * for the shared policy, the last handle) is released. The lock must outlive all handles.
 *
 * Usage:
 * @code
 * UniquePowerLock<hal::IUart> uart_power(nrf_uart);
 *
 * auto uart = uart_power.Lock(); // Resumed
 * uart->Write(data);
 * uart.reset();                  // Suspended
 * @endcode
 */
template <typename T, typename Policy>
class BasicPowerLock : private detail::PowerReleaser<T>
{
public:
    explicit BasicPowerLock(hal::WithPowerControl<T>& object)
        : m_object(object)
    {
    }

    BasicPowerLock(const BasicPowerLock&) = delete;
    BasicPowerLock& operator=(const BasicPowerLock&) = delete;

    /**
     * @brief Resume the object, if needed, and return a handle to it.
     *
     * @return a handle which keeps the object resumed until released
     */
    PowerLockHandle<T> Lock()
    {
        m_policy.Acquire([this]() { m_object.Resume(); });

        return PowerLockHandle<T>(&m_object, detail::PowerUnlocker<T>(this));
    }

private:
    void Release() noexcept final
    {
        m_policy.Release([this]() { m_object.Suspend(); });
    }

    hal::WithPowerControl<T>& m_object;
    Policy m_policy;
};

/// One handle at a time, without locking
template <typename T>
using UniquePowerLock = BasicPowerLock<T, detail::UniquePowerPolicy>;

/// Any number of handles, from any thread
template <typename T>
using SharedPowerLock = BasicPowerLock<T, detail::SharedPowerPolicy>;
