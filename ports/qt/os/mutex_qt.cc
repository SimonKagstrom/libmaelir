#include "mutex.hh"

#include <QMutex>

using namespace os;

namespace
{

QMutex&
Mutex(void* handle)
{
    return *static_cast<QMutex*>(handle);
}

} // namespace

mutex::mutex() noexcept
    : m_handle(new QMutex())
{
}

mutex::~mutex()
{
    delete &Mutex(m_handle);
}

void
mutex::lock() noexcept
{
    Mutex(m_handle).lock();
}

bool
mutex::try_lock() noexcept
{
    return Mutex(m_handle).tryLock();
}

void
mutex::unlock() noexcept
{
    Mutex(m_handle).unlock();
}
