#include "semaphore.hh"

#include "freertos_port.hh"

#include <cassert>

using namespace os;

// m_handle is the SemaphoreHandle_t. Casted directly, since a helper might not be inlined into
// the ISR path

template <ptrdiff_t least_max_value>
counting_semaphore<least_max_value>::counting_semaphore(ptrdiff_t desired) noexcept
    // From the FreeRTOS heap, i.e., internal memory, so that it's usable from ISRs when the cache
    // is disabled
    : m_handle(xSemaphoreCreateCounting(least_max_value, desired))
{
    assert(m_handle);
}

template <ptrdiff_t least_max_value>
counting_semaphore<least_max_value>::~counting_semaphore()
{
    vSemaphoreDelete(static_cast<SemaphoreHandle_t>(m_handle));
}

template <ptrdiff_t least_max_value>
void
counting_semaphore<least_max_value>::release(ptrdiff_t update) noexcept
{
    xSemaphoreGive(static_cast<SemaphoreHandle_t>(m_handle));
}

template <ptrdiff_t least_max_value>
bool FREERTOS_PORT_ISR_ATTR
counting_semaphore<least_max_value>::release_from_isr(ptrdiff_t update) noexcept
{
    BaseType_t woken = false;
    xSemaphoreGiveFromISR(static_cast<SemaphoreHandle_t>(m_handle), &woken);
    return woken;
}

template <ptrdiff_t least_max_value>
void
counting_semaphore<least_max_value>::acquire() noexcept
{
    xSemaphoreTake(static_cast<SemaphoreHandle_t>(m_handle), portMAX_DELAY);
}

template <ptrdiff_t least_max_value>
bool
counting_semaphore<least_max_value>::try_acquire() noexcept
{
    return xSemaphoreTake(static_cast<SemaphoreHandle_t>(m_handle), 0) == pdTRUE;
}

template <ptrdiff_t least_max_value>
bool
counting_semaphore<least_max_value>::try_acquire_for_ms(const milliseconds time)
{
    return xSemaphoreTake(static_cast<SemaphoreHandle_t>(m_handle),
                          time.count() / portTICK_PERIOD_MS) == pdTRUE;
}

namespace os
{

template class counting_semaphore<1>;

}
