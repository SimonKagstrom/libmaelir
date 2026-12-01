#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>
#include <utility>

namespace os::detail
{

/**
 * Lock/unlock for LoadShared/StoreShared, implemented by the port when the shared_ptr below is
 * used. Held only while copying or swapping a pointer.
 *
 * @return a key to pass to UnlockSharedPointers
 */
uint32_t LockSharedPointers() noexcept;

void UnlockSharedPointers(uint32_t key) noexcept;

class ControlBlock
{
public:
    virtual ~ControlBlock() = default;

    std::atomic<uint32_t> m_count {1};
};

template <typename T>
class InplaceControlBlock final : public ControlBlock
{
public:
    template <typename... Args>
    explicit InplaceControlBlock(Args&&... args)
        : m_value(std::forward<Args>(args)...)
    {
    }

    T m_value;
};

/**
 * A minimal std::shared_ptr with atomic reference counts, for when libstdc++ is built without
 * threads. Created only via make_shared, and without weak pointers.
 */
template <typename T>
class shared_ptr
{
public:
    using element_type = T;

    constexpr shared_ptr() noexcept = default;

    constexpr shared_ptr(std::nullptr_t) noexcept
    {
    }

    shared_ptr(const shared_ptr& other) noexcept
        : m_ptr(other.m_ptr)
        , m_block(other.m_block)
    {
        Acquire();
    }

    shared_ptr(shared_ptr&& other) noexcept
        : m_ptr(std::exchange(other.m_ptr, nullptr))
        , m_block(std::exchange(other.m_block, nullptr))
    {
    }

    template <typename U>
        requires std::is_convertible_v<U*, T*>
    shared_ptr(const shared_ptr<U>& other) noexcept
        : m_ptr(other.m_ptr)
        , m_block(other.m_block)
    {
        Acquire();
    }

    template <typename U>
        requires std::is_convertible_v<U*, T*>
    shared_ptr(shared_ptr<U>&& other) noexcept
        : m_ptr(std::exchange(other.m_ptr, nullptr))
        , m_block(std::exchange(other.m_block, nullptr))
    {
    }

    ~shared_ptr()
    {
        Release();
    }

    // Copy and move, also from convertible types
    shared_ptr& operator=(shared_ptr other) noexcept
    {
        swap(other);
        return *this;
    }

    void swap(shared_ptr& other) noexcept
    {
        std::swap(m_ptr, other.m_ptr);
        std::swap(m_block, other.m_block);
    }

    void reset() noexcept
    {
        shared_ptr().swap(*this);
    }

    T* get() const noexcept
    {
        return m_ptr;
    }

    std::add_lvalue_reference_t<T> operator*() const noexcept
    {
        return *m_ptr;
    }

    T* operator->() const noexcept
    {
        return m_ptr;
    }

    explicit operator bool() const noexcept
    {
        return m_ptr != nullptr;
    }

    long use_count() const noexcept
    {
        return m_block ? m_block->m_count.load(std::memory_order_relaxed) : 0;
    }

    template <typename U>
    bool operator==(const shared_ptr<U>& other) const noexcept
    {
        return m_ptr == other.m_ptr;
    }

    bool operator==(std::nullptr_t) const noexcept
    {
        return m_ptr == nullptr;
    }

private:
    template <typename U>
    friend class shared_ptr;

    template <typename U, typename... Args>
    friend shared_ptr<U> make_shared(Args&&... args);

    template <typename U, typename V>
    friend shared_ptr<U> static_pointer_cast(const shared_ptr<V>& other) noexcept;

    // Takes over a reference
    shared_ptr(T* ptr, ControlBlock* block) noexcept
        : m_ptr(ptr)
        , m_block(block)
    {
    }

    void Acquire() noexcept
    {
        if (m_block)
        {
            m_block->m_count.fetch_add(1, std::memory_order_relaxed);
        }
    }

    void Release() noexcept
    {
        if (m_block && m_block->m_count.fetch_sub(1, std::memory_order_acq_rel) == 1)
        {
            delete m_block;
        }
    }

    T* m_ptr {nullptr};
    ControlBlock* m_block {nullptr};
};

template <typename T, typename... Args>
shared_ptr<T>
make_shared(Args&&... args)
{
    auto block = new InplaceControlBlock<T>(std::forward<Args>(args)...);

    return shared_ptr<T>(&block->m_value, block);
}

template <typename T, typename U>
shared_ptr<T>
static_pointer_cast(const shared_ptr<U>& other) noexcept
{
    auto out = shared_ptr<T>(static_cast<T*>(other.m_ptr), other.m_block);

    out.Acquire();
    return out;
}

/** Like std::atomic_load, for a pointer which StoreShared might replace concurrently */
template <typename T>
shared_ptr<T>
LoadShared(const shared_ptr<T>& pointer)
{
    auto key = LockSharedPointers();
    auto out = pointer;
    UnlockSharedPointers(key);

    return out;
}

/** Like std::atomic_store. The old value is released outside the lock */
template <typename T>
void
StoreShared(shared_ptr<T>& pointer, shared_ptr<T> value)
{
    auto key = LockSharedPointers();
    pointer.swap(value);
    UnlockSharedPointers(key);
}

} // namespace os::detail

namespace os
{

#if defined(__GLIBCXX__) && !defined(_GLIBCXX_HAS_GTHREADS)
// libstdc++ without threads (Zephyr), where std::shared_ptr has non-atomic reference counts
using detail::LoadShared;
using detail::make_shared;
using detail::shared_ptr;
using detail::static_pointer_cast;
using detail::StoreShared;
#else
using std::make_shared;
using std::shared_ptr;
using std::static_pointer_cast;

/*
 * We'd like to use std::atomic<std::shared_ptr<T>>, but libc++ (clang) doesn't support that.
 * The free functions are deprecated since C++20, so silence that warning for these only.
 */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
template <typename T>
shared_ptr<T>
LoadShared(const shared_ptr<T>& pointer)
{
    return std::atomic_load_explicit(&pointer, std::memory_order_acquire);
}

template <typename T>
void
StoreShared(shared_ptr<T>& pointer, shared_ptr<T> value)
{
    std::atomic_store_explicit(&pointer, std::move(value), std::memory_order_release);
}
#pragma GCC diagnostic pop
#endif

} // namespace os
