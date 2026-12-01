#include "semaphore.hh"

#include <zephyr/kernel.h>

using namespace os;

namespace
{

k_sem*
Sem(void* handle)
{
    return static_cast<k_sem*>(handle);
}

} // namespace

template <ptrdiff_t least_max_value>
counting_semaphore<least_max_value>::counting_semaphore(ptrdiff_t desired) noexcept
    : m_handle(new k_sem {})
{
    k_sem_init(Sem(m_handle), desired, least_max_value);
}

template <ptrdiff_t least_max_value>
counting_semaphore<least_max_value>::~counting_semaphore()
{
    delete Sem(m_handle);
}

template <ptrdiff_t least_max_value>
void
counting_semaphore<least_max_value>::release(ptrdiff_t update) noexcept
{
    for (auto i = 0; i < update; i++)
    {
        k_sem_give(Sem(m_handle));
    }
}

template <ptrdiff_t least_max_value>
bool
counting_semaphore<least_max_value>::release_from_isr(ptrdiff_t update) noexcept
{
    release(update);

    // Zephyr reschedules on interrupt exit by itself
    return false;
}

template <ptrdiff_t least_max_value>
void
counting_semaphore<least_max_value>::acquire() noexcept
{
    k_sem_take(Sem(m_handle), K_FOREVER);
}

template <ptrdiff_t least_max_value>
bool
counting_semaphore<least_max_value>::try_acquire() noexcept
{
    return k_sem_take(Sem(m_handle), K_NO_WAIT) == 0;
}

template <ptrdiff_t least_max_value>
bool
counting_semaphore<least_max_value>::try_acquire_for_ms(const milliseconds time)
{
    return k_sem_take(Sem(m_handle), K_MSEC(time.count())) == 0;
}

namespace os
{

template class counting_semaphore<1>;

}
