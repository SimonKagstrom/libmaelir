#include "os_implementation.hh"
#include "time.hh"

#include <utility>
#include <zephyr/sys/__assert.h>

using namespace os;

namespace
{

void
ThreadEntry(void* arg, void*, void*)
{
    auto thread = static_cast<ThreadHandle>(arg);

    // Returning exits the thread, which WaitThreadExit joins
    (*thread->m_thread_loop)();
}

// Preemptible, below the main thread (priority 0). Lower numbers are higher priorities in Zephyr
constexpr int
ToZephyrPriority(ThreadPriority priority)
{
    return K_LOWEST_APPLICATION_THREAD_PRIO - (std::to_underlying(priority) -
                                               std::to_underlying(ThreadPriority::kLow));
}

static_assert(ToZephyrPriority(ThreadPriority::kHigh) > 0, "Too few preemptible priorities");

} // namespace

void
os::detail::WaitThreadExit(ThreadHandle thread)
{
    k_thread_join(&thread->m_thread, K_FOREVER);

    k_thread_stack_free(thread->m_stack);
    delete thread->m_thread_loop;
    delete thread;
}

os::ThreadHandle
os::detail::StartThread(const char* name,
                        ThreadCore core [[maybe_unused]],
                        ThreadPriority priority,
                        uint32_t stack_size,
                        const std::function<void()>& thread_loop)
{
    auto out = new ThreadContext {};

    out->m_stack = k_thread_stack_alloc(stack_size, 0);
    __ASSERT(out->m_stack, "no memory for the stack of %s", name);
    out->m_thread_loop = new std::function<void()>(thread_loop);

    // Started after naming it
    k_thread_create(&out->m_thread,
                    out->m_stack,
                    stack_size,
                    ThreadEntry,
                    out,
                    nullptr,
                    nullptr,
                    ToZephyrPriority(priority),
                    0,
                    K_FOREVER);
    k_thread_name_set(&out->m_thread, name);
    k_thread_start(&out->m_thread);

    return out;
}


uint32_t
os::GetTimeStampRaw()
{
    return k_uptime_get_32();
}

milliseconds
os::GetTimeStamp()
{
    return milliseconds(os::GetTimeStampRaw());
}

void
os::Sleep(milliseconds delay)
{
    k_msleep(delay.count());
}
