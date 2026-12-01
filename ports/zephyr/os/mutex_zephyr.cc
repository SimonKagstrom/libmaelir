#include "mutex.hh"

#include <zephyr/kernel.h>

using namespace os;

namespace
{

k_mutex*
Mutex(void* handle)
{
    return static_cast<k_mutex*>(handle);
}

} // namespace

// k_mutex has priority inheritance. It's recursive, which is fine for a non-recursive API
mutex::mutex() noexcept
    : m_handle(new k_mutex {})
{
    k_mutex_init(Mutex(m_handle));
}

mutex::~mutex()
{
    delete Mutex(m_handle);
}

void
mutex::lock() noexcept
{
    k_mutex_lock(Mutex(m_handle), K_FOREVER);
}

bool
mutex::try_lock() noexcept
{
    return k_mutex_lock(Mutex(m_handle), K_NO_WAIT) == 0;
}

void
mutex::unlock() noexcept
{
    k_mutex_unlock(Mutex(m_handle));
}
