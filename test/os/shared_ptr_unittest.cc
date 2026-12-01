#include "shared_ptr.hh"

#include <mutex>

namespace
{

std::mutex g_mutex;

} // namespace

// For testing os::detail::shared_ptr on the host
uint32_t
os::detail::LockSharedPointers() noexcept
{
    g_mutex.lock();
    return 0;
}

void
os::detail::UnlockSharedPointers(uint32_t) noexcept
{
    g_mutex.unlock();
}
