#include "os_implementation.hh"
#include "reset_device.hh"
#include "semaphore.hh"
#include "time.hh"

#include <QThread>
#include <cstdio>


namespace
{
// WaitThreadExit owns the context. QThreadStorage would delete a pointer on exit.
thread_local os::ThreadHandle g_current_thread = nullptr;
}


using namespace os;

namespace os
{
struct ThreadContext
{
    os::binary_semaphore m_suspend_semaphore {0};
    QThread* m_thread;
};

} // namespace os


os::ThreadHandle
os::detail::GetCurrentThread()
{
    return g_current_thread;
}

void
os::detail::WaitThreadExit(ThreadHandle thread)
{
    thread->m_thread->wait();
    delete thread->m_thread;
    delete thread;
}

ThreadHandle
os::detail::StartThread(const char* name,
                        ThreadCore,
                        ThreadPriority,
                        uint32_t,
                        const std::function<void()>& thread_loop)
{
    auto out = new ThreadContext;
    out->m_thread = QThread::create([thread_loop, out]() {
        g_current_thread = out;
        thread_loop();
    });

    out->m_thread->setObjectName(name);
    out->m_thread->start();

    return out;
}


void
os::detail::AwakeThread(ThreadHandle thread)
{
    thread->m_suspend_semaphore.release();
}

void
os::detail::SuspendThread(ThreadHandle thread)
{
    auto current_thread = GetCurrentThread();
    assert(current_thread == thread);

    thread->m_suspend_semaphore.acquire();
}


milliseconds
os::GetTimeStamp()
{
    static auto at_start = std::chrono::high_resolution_clock::now();

    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::high_resolution_clock::now() - at_start);
}

uint32_t
os::GetTimeStampRaw()
{
    return GetTimeStamp().count();
}

void
os::Sleep(milliseconds delay)
{
    QThread::msleep(delay.count());
}

void
os::ResetDevice()
{
    printf("os::ResetDevice: Ignored on the host\n");
}
