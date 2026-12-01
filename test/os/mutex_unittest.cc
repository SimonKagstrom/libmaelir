#include "mutex.hh"

#include <mutex>

using namespace os;

namespace
{

std::mutex&
Mutex(void* handle)
{
    return *static_cast<std::mutex*>(handle);
}

} // namespace

mutex::mutex() noexcept
    : m_handle(new std::mutex())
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
    return Mutex(m_handle).try_lock();
}

void
mutex::unlock() noexcept
{
    Mutex(m_handle).unlock();
}
