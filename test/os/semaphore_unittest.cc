#include "os/thread.hh"
#include "semaphore.hh"

#include <vector>

using namespace os;

namespace
{

struct Impl
{
    Impl(int desired)
        : value(desired)
    {
    }

    int value;
    std::vector<ThreadHandle> waiting_threads;
};

Impl&
GetImpl(void* handle)
{
    return *static_cast<Impl*>(handle);
}

template <ptrdiff_t least_max_value>
void
DoRelease(Impl& impl, ptrdiff_t update)
{
    impl.value =
        std::clamp(impl.value + static_cast<int>(update), 0, static_cast<int>(least_max_value));

    for (auto& thread : impl.waiting_threads)
    {
        os::AwakeThread(thread);
    }
    impl.waiting_threads.clear();
}

} // namespace


template <ptrdiff_t least_max_value>
counting_semaphore<least_max_value>::counting_semaphore(ptrdiff_t desired) noexcept
    : m_handle(new Impl(static_cast<int>(desired)))
{
}

template <ptrdiff_t least_max_value>
counting_semaphore<least_max_value>::~counting_semaphore()
{
    delete &GetImpl(m_handle);
}

template <ptrdiff_t least_max_value>
void
counting_semaphore<least_max_value>::release(ptrdiff_t update) noexcept
{
    // Like xSemaphoreGive(), not allowed from interrupts
    if (os::detail::InInterruptContext())
    {
        os::detail::NonIsrCallsInInterruptContext()++;
    }

    DoRelease<least_max_value>(GetImpl(m_handle), update);
}

template <ptrdiff_t least_max_value>
bool
counting_semaphore<least_max_value>::release_from_isr(ptrdiff_t update) noexcept
{
    DoRelease<least_max_value>(GetImpl(m_handle), update);

    return false;
}

template <ptrdiff_t least_max_value>
void
counting_semaphore<least_max_value>::acquire() noexcept
{
    auto& impl = GetImpl(m_handle);

    if (impl.value == 0)
    {
        auto thread = os::GetCurrentThread();
        os::SuspendThread(thread);
        impl.waiting_threads.push_back(thread);
        return;
    }
    impl.value = std::clamp(impl.value - 1, 0, static_cast<int>(least_max_value));
}

template <ptrdiff_t least_max_value>
bool
counting_semaphore<least_max_value>::try_acquire() noexcept
{
    auto& impl = GetImpl(m_handle);

    if (impl.value == 0)
    {
        return false;
    }
    impl.value = std::clamp(impl.value - 1, 0, static_cast<int>(least_max_value));
    return true;
}

template <ptrdiff_t least_max_value>
bool
counting_semaphore<least_max_value>::try_acquire_for_ms(const milliseconds time)
{
    auto got = try_acquire();
    if (got)
    {
        return true;
    }

    os::SuspendThread(os::GetCurrentThread());

    return false;
}

namespace os
{

template class counting_semaphore<1>;

}
