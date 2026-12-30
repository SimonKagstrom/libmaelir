#include "os_implementation.hh"

#include <QMutex>

void
os::detail::InitMutex(NativeMutex& mutex)
{
    mutex = new QMutex();
}

void
os::detail::DestroyMutex(NativeMutex& mutex)
{
    delete mutex;
}

void
os::detail::LockMutex(NativeMutex& mutex)
{
    mutex->lock();
}

bool
os::detail::TryLockMutex(NativeMutex& mutex)
{
    return mutex->tryLock();
}

void
os::detail::UnlockMutex(NativeMutex& mutex)
{
    mutex->unlock();
}
