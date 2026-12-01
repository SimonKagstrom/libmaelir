#include "mutex.hh"

#include "freertos_port.hh"

#include <cassert>

using namespace os;

namespace
{

SemaphoreHandle_t
Mutex(void* handle)
{
    return static_cast<SemaphoreHandle_t>(handle);
}

} // namespace

// A FreeRTOS mutex has priority inheritance. Not usable from ISRs
mutex::mutex() noexcept
    : m_handle(xSemaphoreCreateMutex())
{
    assert(m_handle);
}

mutex::~mutex()
{
    vSemaphoreDelete(Mutex(m_handle));
}

void
mutex::lock() noexcept
{
    xSemaphoreTake(Mutex(m_handle), portMAX_DELAY);
}

bool
mutex::try_lock() noexcept
{
    return xSemaphoreTake(Mutex(m_handle), 0) == pdTRUE;
}

void
mutex::unlock() noexcept
{
    xSemaphoreGive(Mutex(m_handle));
}
