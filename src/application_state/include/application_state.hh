#pragma once

#include "event_notifier.hh"
#include "generated_application_state.hh"
#include "listener_cookie.hh"
#include "mutex.hh"
#include "shared_ptr.hh"

#include <algorithm>
#include <array>
#include <atomic>
#include <etl/bitset.h>
#include <etl/delegate.h>
#include <etl/vector.h>
#include <memory>
#include <mutex>
#include <string_view>
#include <type_traits>
#include <utility>

using ParameterBitset = etl::bitset<AS::kLastIndex + 1, uint32_t>;

// Fit in an uint32_t
constexpr auto kMaxApplicationStateListeners = 32;
using ListenerBitset = etl::bitset<kMaxApplicationStateListeners, uint32_t>;

namespace AS::storage
{

template <typename T>
os::shared_ptr<const T>
LoadShared(const os::shared_ptr<T>& pointer)
{
    return os::LoadShared(pointer);
}

template <typename T>
void
StoreShared(os::shared_ptr<T>& pointer, os::shared_ptr<T> value)
{
    os::StoreShared(pointer, std::move(value));
}

// The smallest element which fits Size bits, or uint32_t for several elements
template <size_t Size>
using bitset_element =
    std::conditional_t<Size <= 8, uint8_t, std::conditional_t<Size <= 16, uint16_t, uint32_t>>;

template <class... T>
struct partial_state : public T...
{
    template <typename S>
    auto& GetRef()
    {
        return static_cast<S&>(*this).template GetRef<S>();
    }

    template <typename S>
    const auto& GetConstRef() const
    {
        return static_cast<const S&>(*this).template GetConstRef<S>();
    }

    static consteval auto PartialCount()
    {
        return sizeof...(T);
    }

    template <typename S>
    static consteval auto PartialIndexOf()
    {
        static_assert((std::is_same_v<S, T> || ...), "Type is not part of this partial_state");

        constexpr std::array<bool, sizeof...(T)> matches {std::is_same_v<S, T>...};
        for (size_t index = 0; index < matches.size(); ++index)
        {
            if (matches[index])
            {
                return index;
            }
        }

        return size_t {0};
    }

    // At least one bit, also when all parameters were orphans
    using ParameterBitset = etl::bitset<std::max(sizeof...(T), size_t {1}),
                                        bitset_element<std::max(sizeof...(T), size_t {1})>>;
};

// The type of the value of a parameter, e.g., GpsData for AS::gps::position
template <typename S>
using value_type_of = std::remove_cvref_t<decltype(std::declval<S&>().template GetRef<S>())>;

/*
 * How a read-only cache holds a parameter: Atomics by value, and others as a pointer to the
 * published value. A published value is never modified, and a changed value is always
 * published with a new pointer. Pulling therefore only copies the pointer, and an unchanged
 * pointer means an unchanged value.
 */
template <typename S>
using cached_type_of =
    std::conditional_t<S::IsAtomic(), value_type_of<S>, os::shared_ptr<const value_type_of<S>>>;

/*
 * What a read-only cache's Get() returns: Atomics by value, and others by reference. Explicit, so
 * that a Get() in a discarded "if constexpr" branch isn't instantiated, e.g., of an orphan
 */
template <typename S>
using cache_get_type_of =
    std::conditional_t<S::IsAtomic(), value_type_of<S>, const value_type_of<S>&>;

template <typename S>
struct cache_slot
{
    cached_type_of<S> value {};
};

template <class... T>
struct cached_state : public cache_slot<T>...
{
    template <typename S>
    auto& Slot()
    {
        return static_cast<cache_slot<S>&>(*this).value;
    }

    template <typename S>
    const auto& Slot() const
    {
        return static_cast<const cache_slot<S>&>(*this).value;
    }
};

template <class... T>
consteval bool
HasInPlace(AS::parameter_list<T...>)
{
    return (T::IsInPlace() || ...);
}

// No parameters (also in the groups) are in-place, i.e., they can be copied
template <class... T>
concept copyable = !(HasInPlace(typename T::parameters {}) || ...);

} // namespace AS::storage

/**
 * @brief The state shared between threads
 *
 * A list of parameters (AttachListener<...>() etc) can also contain groups, which is the same as
 * listing all parameters in the group. This is what AS::expand does below.
 *
 * Parameters with "in_place: true" are only accessed via LockWritable() and LockReadable(), and
 * can't be in the lists (or in the groups in them), except for AttachListener().
 *
 * Orphans (parameters without a default value) aren't in the state, and are left out of the
 * lists. Code using them is guarded with "if constexpr (S::IsPresent())", see README.md.
 */
class ApplicationState
{
public:
    // Use via PartialReadOnlyCache, where T... can also be groups
    template <class... T>
    class PartialReadOnlyCacheImpl
    {
    public:
        class Checkout
        {
        public:
            friend class PartialReadOnlyCacheImpl;

            Checkout() = delete;
            Checkout(const Checkout&) = delete;
            Checkout& operator=(const Checkout&) = delete;
            Checkout(Checkout&&) = delete;
            Checkout& operator=(Checkout&&) = delete;

            template <typename S>
            bool IsChanged() const
            {
                return m_changed.test(PartialState::template PartialIndexOf<S>());
            }

            template <typename S>
            const Checkout& OnChanged(const auto& callback) const
            {
                if (IsChanged<S>())
                {
                    callback();
                }

                return *this;
            }

            template <typename S>
            const Checkout& OnNewValue(const auto& callback) const
            {
                if (IsChanged<S>())
                {
                    callback(ValueAt<S>(m_state_index));
                }

                return *this;
            }

            template <typename S>
            const Checkout& OnChangedValue(const auto& callback) const
            {
                if (IsChanged<S>())
                {
                    callback(ValueAt<S>(!m_state_index), ValueAt<S>(m_state_index));
                }

                return *this;
            }

            /**
             * @brief Return the value of the local storage
             *
             * Atomic parameters are returned by value, and others by reference to avoid
             * copying. The reference is valid until the second Pull() after it was taken,
             * i.e., after the next Pull() it refers to the previous value.
             */
            template <typename S>
            AS::storage::cache_get_type_of<S> Get() const
            {
                return ValueAt<S>(m_state_index);
            }

        private:
            using PartialState = AS::storage::partial_state<T...>;
            using CachedState = AS::storage::cached_state<T...>;

            explicit Checkout(ApplicationState& parent)
                : m_parent(parent)
            {
                m_state[0] = Load();
                m_state[1] = m_state[0];
            }

            // Read the global state. Only pointers are copied for non-atomics, so the
            // lock (for a consistent view of multiple parameters) is held only briefly
            CachedState Load() const
            {
                CachedState out;
                auto lock = GetLock();

                ((out.template Slot<T>() = m_parent.template Get<T>()), ...);

                return out;
            }

            template <typename S>
            void UpdateChanges(uint8_t cur, uint8_t next)
            {
                const auto& old_value = m_state[cur].template Slot<S>();
                const auto& new_value = m_state[next].template Slot<S>();

                bool changed;
                if constexpr (S::IsAtomic())
                {
                    changed = old_value != new_value;
                }
                else
                {
                    // Only compare the values if a new value has been published. They can
                    // still be equal, e.g., if changed back and forth between two pulls
                    changed = old_value != new_value && *old_value != *new_value;
                }

                if (changed)
                {
                    m_changed.set(PartialState::template PartialIndexOf<S>());
                }
            }

            template <typename S>
            const auto& ValueAt(uint8_t index) const
            {
                // Require that S is in T...
                static_assert(std::disjunction_v<std::is_same<S, T>...>);

                const auto& slot = m_state[index].template Slot<S>();
                if constexpr (S::IsAtomic())
                {
                    return slot;
                }
                else
                {
                    return *slot;
                }
            }

            std::unique_lock<os::mutex> GetLock() const
            {
                if constexpr (sizeof...(T) == 1)
                {
                    // No mutex needed here
                    return std::unique_lock<os::mutex>();
                }
                return std::unique_lock<os::mutex>(m_parent.m_mutex);
            }

            ApplicationState& m_parent;

            std::array<CachedState, 2> m_state;
            uint8_t m_state_index {0};
            PartialState::ParameterBitset m_changed;
        };

        friend class ApplicationState;

        PartialReadOnlyCacheImpl(const PartialReadOnlyCacheImpl&) = delete;
        PartialReadOnlyCacheImpl& operator=(const PartialReadOnlyCacheImpl&) = delete;
        PartialReadOnlyCacheImpl(PartialReadOnlyCacheImpl&&) = delete;
        PartialReadOnlyCacheImpl& operator=(PartialReadOnlyCacheImpl&&) = delete;

        explicit PartialReadOnlyCacheImpl(ApplicationState& parent)
            : m_checkout(parent)
        {
        }

        const Checkout& Pull()
        {
            m_checkout.m_changed.reset();
            const uint8_t cur = m_checkout.m_state_index;
            const uint8_t next = !cur;

            // Assigned outside the lock, since replacing the old pointers can free values
            m_checkout.m_state[next] = m_checkout.Load();

            (m_checkout.template UpdateChanges<T>(cur, next), ...);
            m_checkout.m_state_index = next;

            return m_checkout;
        }


        /// Return the value of the local storage, see Checkout::Get()
        template <typename S>
        AS::storage::cache_get_type_of<S> Get() const
        {
            return m_checkout.template Get<S>();
        }

    private:
        Checkout m_checkout;
    };

    template <class... T>
        requires AS::storage::copyable<T...>
    using PartialReadOnlyCache = AS::expand<PartialReadOnlyCacheImpl, T...>;


    template <class... T>
    class PartialSnapshot
    {
    public:
        friend class ApplicationState;

        PartialSnapshot(const PartialSnapshot&) = delete;
        PartialSnapshot& operator=(const PartialSnapshot&) = delete;
        PartialSnapshot(PartialSnapshot&&) = delete;
        PartialSnapshot& operator=(PartialSnapshot&&) = delete;


        ~PartialSnapshot()
        {
            if (m_changed.none())
            {
                return;
            }

            ParameterBitset global_changed;

            std::lock_guard lock(m_parent.m_mutex);

            (WriteBack<T>(global_changed), ...);

            m_parent.NotifyMultipleChanges(global_changed);
        }

        /// Return a reference to the local value
        template <typename S>
        AS::storage::value_type_of<S>& GetWritableReference()
        {
            // Assume it being changed when a reference is used (the actual check will be during writeback)
            m_changed.set(PartialState::template PartialIndexOf<S>());

            return GetReference<S>();
        }

        /// Return the value of the local storage
        template <typename S>
        AS::storage::value_type_of<S> Get()
        {
            return GetReference<S>();
        }


        /// Write a value, which is converted to the type of the parameter by the caller
        template <typename S>
        void Set(AS::storage::value_type_of<S> value)
        {
            static_assert(std::disjunction_v<std::is_same<S, T>...>);

            m_state.template GetRef<S>() = std::move(value);
            m_changed.set(PartialState::template PartialIndexOf<S>());
        }

    private:
        explicit PartialSnapshot(ApplicationState& parent)
            : m_parent(parent)
        {
            // Hold the lock since the GetValue might refer to a shared_ptr
            std::lock_guard lock(m_parent.m_mutex);

            (void)std::initializer_list<int> {
                (m_state.template GetRef<T>() = m_parent.GetValue<T>(), 0)...};
        }

        template <typename S>
        auto& GetReference()
        {
            // Require that S is in T...
            static_assert(std::disjunction_v<std::is_same<S, T>...>);

            return m_state.template GetRef<S>();
        }

        // Called with the lock held. The value is moved, since the snapshot is being destroyed
        template <typename S>
        void WriteBack(ParameterBitset& global_changed)
        {
            if (m_changed.test(PartialState::template PartialIndexOf<S>()))
            {
                m_parent.template SetNoLockCollectChanged<S>(std::move(GetReference<S>()),
                                                             global_changed);
            }
        }

        using PartialState = AS::storage::partial_state<T...>;

        ApplicationState& m_parent;
        PartialState m_state;

        PartialState::ParameterBitset m_changed;
    };


    template <class... T>
    class QueuedWriter
    {
    public:
        friend class ApplicationState;

        QueuedWriter(const QueuedWriter&) = delete;
        QueuedWriter& operator=(const QueuedWriter&) = delete;
        QueuedWriter(QueuedWriter&&) = delete;
        QueuedWriter& operator=(QueuedWriter&&) = delete;

        ~QueuedWriter()
        {
            if (m_changed.none())
            {
                return;
            }
            ParameterBitset global_changed;

            std::lock_guard lock(m_parent.m_mutex);

            (WriteBack<T>(global_changed), ...);

            m_parent.NotifyMultipleChanges(global_changed);
        }

        /// Write a value, which is converted to the type of the parameter by the caller
        template <typename S>
        void Set(AS::storage::value_type_of<S> value)
        {
            static_assert(std::disjunction_v<std::is_same<S, T>...>);

            m_state.template GetRef<S>() = std::move(value);
            m_changed.set(PartialState::template PartialIndexOf<S>());
        }

    private:
        explicit QueuedWriter(ApplicationState& parent)
            : m_parent(parent)
        {
            // No initialization, these are write-only
        }

        // Called with the lock held. The value is moved, since the writer is being destroyed
        template <typename S>
        void WriteBack(ParameterBitset& global_changed)
        {
            if (m_changed.test(PartialState::template PartialIndexOf<S>()))
            {
                m_parent.template SetNoLockCollectChanged<S>(
                    std::move(m_state.template GetRef<S>()), global_changed);
            }
        }

        using PartialState = AS::storage::partial_state<T...>;

        ApplicationState& m_parent;
        PartialState m_state;

        PartialState::ParameterBitset m_changed;
    };


    /**
     * @brief A locked in-place parameter, from LockWritable() or LockReadable()
     *
     * Used as a pointer to the value, which is const if readable only. Unlocked on destruction,
     * and the listeners are thereafter notified if it's writable.
     */
    template <typename S, typename Value>
    class LockedReference
    {
    public:
        friend class ApplicationState;

        LockedReference(const LockedReference&) = delete;
        LockedReference& operator=(const LockedReference&) = delete;
        LockedReference(LockedReference&&) = delete;
        LockedReference& operator=(LockedReference&&) = delete;

        ~LockedReference()
        {
            m_parameter.mutex.unlock();

            if constexpr (!std::is_const_v<Value>)
            {
                std::lock_guard lock(m_parent.m_mutex);

                m_parent.NotifyChange(AS::IndexOf<S>());
            }
        }

        Value& operator*() const&
        {
            return m_parameter.value;
        }

        // Would refer to an unlocked value after the statement
        Value& operator*() const&& = delete;

        Value* operator->() const
        {
            return &m_parameter.value;
        }

    private:
        using Parameter = AS::storage::in_place<std::remove_const_t<Value>>;

        LockedReference(ApplicationState& parent, Parameter& parameter)
            : m_parent(parent)
            , m_parameter(parameter)
        {
            m_parameter.mutex.lock();
        }

        ApplicationState& m_parent;
        Parameter& m_parameter;
    };


    ApplicationState();


    /**
     * @brief Notify the notifier when any of the parameters (or those in groups) change
     *
     * Orphans are left out. If all are, there's nothing to listen to, so no listener is
     * attached and the returned cookie is empty.
     */
    template <class... T>
    ListenerCookie AttachListener(IEventNotifier& notifier)
    {
        static_assert((sizeof...(T) > 0) && "AttachListener requires at least one parameter");
        ParameterBitset interested;

        (SetBits(interested, AS::present(typename T::parameters {})), ...);
        if (interested.none())
        {
            return {};
        }

        return DoAttachListener(interested, notifier);
    }

    /**
     * @brief Checkout a snapshot of a subset of the global state
     *
     * The snapshot is cached, so global writes do not affect it. Writes are
     * written back on destruction. Reads/writes can only be done of the subset.
     *
     * Note that the write-back is of whole values, without checking for other writes
     * since the checkout. A read-modify-write in a snapshot can therefore overwrite (lose)
     * a concurrent write from another thread, e.g., two threads changing different fields
     * of the same struct. This is fine with a single writer thread per parameter, which is
     * the normal case. Use a group instead of a struct if the fields have different writers.
     *
     * @tparam T a list of members of the global state
     * @return the partial snapshot
     */
    template <class... T>
        requires AS::storage::copyable<T...>
    auto CheckoutPartialSnapshot()
    {
        return AS::expand<PartialSnapshot, T...>(*this);
    }

    /**
     * @brief Checkout a queued writer of a subset of the global state
     *
     * This is write-only, and can only write the subset. Writes are written back
     * on destruction.
     *
     * @tparam T a list of members of the global state
     * @return the queued writer
     */

    template <class... T>
        requires AS::storage::copyable<T...>
    auto CheckoutQueuedWriter()
    {
        return AS::expand<QueuedWriter, T...>(*this);
    }

    /**
     * @brief Set parameters (or all in groups) to their default values
     *
     * Written together, as by a queued writer.
     *
     * @tparam T a list of members of the global state
     */
    template <class... T>
        requires AS::storage::copyable<T...>
    void Reset()
    {
        DoReset(AS::expand<AS::parameter_list, T...> {});
    }

    // Read-only gets are allowed, so this is public
    template <typename T>
        requires AS::storage::copyable<T>
    auto Get()
    {
        if constexpr (T::IsAtomic())
        {
            return m_global_state.GetRef<T>().load();
        }
        else
        {
            /* On return, the shared_ptr to const ensures the value stays alive even if
             * it's written, until the reader is done with it.
             */
            return AS::storage::LoadShared(m_global_state.GetRef<T>());
        }
    }

    /**
     * @brief Write a single member of the global state
     *
     * The write is done (and listeners notified) immediately. Use a queued writer
     * to update multiple members together.
     *
     * The value is converted to the type of the parameter by the caller, i.e., before
     * comparing it with the current value. An rvalue is moved into the global state.
     */
    template <typename T>
        requires AS::storage::copyable<T>
    void Set(AS::storage::value_type_of<T> value)
    {
        std::lock_guard lock(m_mutex);
        SetNoLock<T>(std::move(value));
    }

    /**
     * @brief Lock an in-place parameter for writing
     *
     *   {
     *       auto track = state.LockWritable<AS::track>();
     *       track->AddPoint(point);
     *   }
     *
     * The value is written directly, and is locked until the returned reference is destroyed. The
     * listeners are then always notified, since the value isn't compared.
     *
     * Hold it briefly, since others (also readers) wait for it. The lock isn't recursive, so don't
     * lock the same parameter again while holding it, nor another in-place parameter (which can
     * deadlock if another thread does it in the other order).
     *
     * @tparam T an in-place parameter
     * @return the locked reference, used as a pointer to the value
     */
    template <typename T>
        requires(T::IsInPlace())
    [[nodiscard]] auto LockWritable()
    {
        return LockedReference<T, AS::storage::value_type_of<T>>(*this, m_global_state.GetRef<T>());
    }

    /**
     * @brief Lock an in-place parameter for reading
     *
     * As LockWritable(), but the value is const and no-one is notified. Also readers wait for
     * each other.
     *
     * @tparam T an in-place parameter
     * @return the locked reference, used as a pointer to the const value
     */
    template <typename T>
        requires(T::IsInPlace())
    [[nodiscard]] auto LockReadable()
    {
        return LockedReference<T, const AS::storage::value_type_of<T>>(*this,
                                                                       m_global_state.GetRef<T>());
    }

private:
    class ListenerImpl;
    class StateImpl;

    // Set the bits of all parameters in the list
    template <class... T>
    static void SetBits(ParameterBitset& bits, AS::parameter_list<T...>)
    {
        (bits.set<AS::IndexOf<T>()>(), ...);
    }

    template <class... T>
    void DoReset(AS::parameter_list<T...>)
    {
        QueuedWriter<T...> qw(*this);

        (qw.template Set<T>(AS::DefaultValue<T>()), ...);
    }

    // Called with the lock held, so the pointer can't be replaced (no LoadShared needed)
    template <typename T>
    auto GetValue()
    {
        if constexpr (T::IsAtomic())
        {
            return m_global_state.GetRef<T>().load();
        }
        else
        {
            return *m_global_state.GetRef<T>();
        }
    }

    // Called with the lock held, as GetValue. Compares without copying the current value
    template <typename T>
    bool IsCurrentValue(const auto& value)
    {
        if constexpr (T::IsAtomic())
        {
            return value == m_global_state.GetRef<T>().load();
        }
        else
        {
            return value == *m_global_state.GetRef<T>();
        }
    }

    template <typename T>
    void DoSetValue(auto&& value)
    {
        if constexpr (T::IsAtomic())
        {
            m_global_state.GetRef<T>() = value;
        }
        else
        {
            using pointer_type = std::remove_reference_t<decltype(m_global_state.GetRef<T>())>;
            using element_type = typename pointer_type::element_type;

            AS::storage::StoreShared(
                m_global_state.GetRef<T>(),
                os::make_shared<element_type>(std::forward<decltype(value)>(value)));
        }
    }

    template <typename T>
    void SetNoLock(auto&& value)
    {
        if (IsCurrentValue<T>(value))
        {
            return;
        }

        DoSetValue<T>(std::forward<decltype(value)>(value));

        NotifyChange(AS::IndexOf<T>());
    }

    template <typename T>
    void SetNoLockCollectChanged(auto&& value, ParameterBitset& changed)
    {
        if (IsCurrentValue<T>(value))
        {
            return;
        }

        DoSetValue<T>(std::forward<decltype(value)>(value));

        changed.set(AS::IndexOf<T>());
    }

    ListenerCookie DoAttachListener(const ParameterBitset& interested, IEventNotifier& notifier);
    void NotifyChange(unsigned index);

    void NotifyMultipleChanges(const ParameterBitset& changed);

    void NotifyListeners(const ListenerBitset& listeners);

    AS::storage::state m_global_state;

    os::mutex m_mutex;

    // The listeners of each parameter
    std::array<ListenerBitset, AS::kLastIndex + 1> m_listeners;
    std::vector<IEventNotifier*> m_listener_notifiers_by_index;
    std::vector<uint8_t> m_reclaimed_listener_indices;
};
