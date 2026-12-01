#include "shared_ptr.hh"

#include <zephyr/kernel.h>

static_assert(std::is_same_v<os::shared_ptr<int>, os::detail::shared_ptr<int>>,
              "std::shared_ptr isn't thread-safe with the Zephyr SDK libstdc++");

namespace
{

k_spinlock g_lock;

} // namespace

uint32_t
os::detail::LockSharedPointers() noexcept
{
    return k_spin_lock(&g_lock).key;
}

void
os::detail::UnlockSharedPointers(uint32_t key) noexcept
{
    k_spin_unlock(&g_lock, k_spinlock_key_t {static_cast<int>(key)});
}
