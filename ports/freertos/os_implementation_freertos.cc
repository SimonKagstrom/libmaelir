#include "base_thread.hh"
#include "freertos_port.hh"
#include "reset_device.hh"
#include "time.hh"

using namespace os;

namespace
{

void
ThreadEntry(void* arg)
{
    auto thread = static_cast<ThreadHandle>(arg);

    (*thread->m_thread_loop)();
    xSemaphoreGive(thread->m_exited);

    // FreeRTOS tasks must not return. WaitThreadExit deletes the task
    vTaskSuspend(nullptr);
}

} // namespace

void
os::detail::WaitThreadExit(ThreadHandle thread)
{
    xSemaphoreTake(thread->m_exited, portMAX_DELAY);

    // Suspended also means not running on any core, so the task is deleted immediately and
    // the memory can be freed
    while (eTaskGetState(GetTask(thread)) != eSuspended)
    {
        vTaskDelay(1);
    }
    vTaskDelete(GetTask(thread));
    vSemaphoreDelete(thread->m_exited);

    delete thread->m_thread_loop;
    freertos_port::FreeMem(thread->m_stack);
    freertos_port::FreeMem(thread);
}

os::ThreadHandle
os::detail::StartThread(const char* name,
                        ThreadCore core,
                        ThreadPriority priority,
                        uint32_t stack_size,
                        const std::function<void()>& thread_loop)
{
    auto prio = std::to_underlying(priority);

    static_assert(tskIDLE_PRIORITY == 0, "FreeRTOS priority assumption broken");
    static_assert(std::to_underlying(ThreadPriority::kLow) > tskIDLE_PRIORITY,
                  "FreeRTOS priority assumption broken");
    assert(prio < configMAX_PRIORITIES);
    assert(prio > 0);

    // Zeroed, and in internal memory as FreeRTOS requires for the TCB and stack
    auto out = static_cast<ThreadContext*>(
        freertos_port::AllocFastMem(alignof(ThreadContext), sizeof(ThreadContext)));
    assert(out);
    out->m_stack = static_cast<StackType_t*>(
        freertos_port::AllocFastMem(portBYTE_ALIGNMENT, stack_size * sizeof(StackType_t)));
    assert(out->m_stack);
    out->m_exited = xSemaphoreCreateBinaryStatic(&out->m_exited_buffer);
    out->m_thread_loop = new std::function<void()>(thread_loop);

    [[maybe_unused]] auto task = freertos_port::CreateStaticTask(
        ThreadEntry, name, stack_size, out, prio, out->m_stack, &out->m_tcb, core);
    assert(task == GetTask(out));

    return out;
}


uint32_t
os::GetTimeStampRaw()
{
    return pdTICKS_TO_MS(xTaskGetTickCount());
}

milliseconds
os::GetTimeStamp()
{
    auto ms_count = os::GetTimeStampRaw();

    return milliseconds(ms_count);
}

void
os::Sleep(milliseconds delay)
{
    vTaskDelay(pdMS_TO_TICKS(delay.count()));
}

void
os::ResetDevice()
{
    freertos_port::ResetDevice();
}
