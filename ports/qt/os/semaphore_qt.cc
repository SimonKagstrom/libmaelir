#include "os_implementation.hh"

#include <QSemaphore>

void
os::detail::InitSemaphore(NativeSemaphore& semaphore,
                          ptrdiff_t desired,
                          ptrdiff_t max [[maybe_unused]])
{
    semaphore = new QSemaphore(desired);
}

void
os::detail::DestroySemaphore(NativeSemaphore& semaphore)
{
    delete semaphore;
}

void
os::detail::ReleaseSemaphore(NativeSemaphore& semaphore, ptrdiff_t update)
{
    semaphore->release(update);
}

bool
os::detail::ReleaseSemaphoreFromIsr(NativeSemaphore& semaphore, ptrdiff_t update)
{
    ReleaseSemaphore(semaphore, update);

    return false;
}

void
os::detail::AcquireSemaphore(NativeSemaphore& semaphore)
{
    semaphore->acquire();
}

bool
os::detail::TryAcquireSemaphore(NativeSemaphore& semaphore)
{
    return semaphore->tryAcquire();
}

bool
os::detail::TryAcquireSemaphoreFor(NativeSemaphore& semaphore, milliseconds time)
{
    return semaphore->tryAcquire(1, time.count());
}
