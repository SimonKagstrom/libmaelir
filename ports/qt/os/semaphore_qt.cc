#include "semaphore.hh"

#include <QSemaphore>

using namespace os;

namespace
{

QSemaphore&
Sem(void* handle)
{
    return *static_cast<QSemaphore*>(handle);
}

} // namespace


template <ptrdiff_t least_max_value>
counting_semaphore<least_max_value>::counting_semaphore(ptrdiff_t desired) noexcept
    : m_handle(new QSemaphore(desired))
{
}

template <ptrdiff_t least_max_value>
counting_semaphore<least_max_value>::~counting_semaphore()
{
    delete &Sem(m_handle);
}

template <ptrdiff_t least_max_value>
void
counting_semaphore<least_max_value>::release(ptrdiff_t update) noexcept
{
    Sem(m_handle).release(update);
}

template <ptrdiff_t least_max_value>
bool
counting_semaphore<least_max_value>::release_from_isr(ptrdiff_t update) noexcept
{
    release(update);

    return false;
}

template <ptrdiff_t least_max_value>
void
counting_semaphore<least_max_value>::acquire() noexcept
{
    Sem(m_handle).acquire();
}

template <ptrdiff_t least_max_value>
bool
counting_semaphore<least_max_value>::try_acquire() noexcept
{
    return Sem(m_handle).tryAcquire();
}

template <ptrdiff_t least_max_value>
bool
counting_semaphore<least_max_value>::try_acquire_for_ms(const milliseconds time)
{
    return Sem(m_handle).tryAcquire(1, time.count());
}

namespace os
{

template class counting_semaphore<1>;

}
