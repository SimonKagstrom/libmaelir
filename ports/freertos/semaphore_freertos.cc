#include "os_implementation.hh"

bool FREERTOS_PORT_ISR_ATTR
os::detail::ReleaseSemaphoreFromIsr(NativeSemaphore& semaphore, ptrdiff_t update [[maybe_unused]])
{
    BaseType_t woken = false;
    xSemaphoreGiveFromISR(semaphore, &woken);
    return woken;
}
