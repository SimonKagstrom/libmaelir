#pragma once

// ESP-IDF hooks for the generic FreeRTOS port (ports/freertos)

#include "thread_parameters.hh"

#include <cstddef>
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <utility>

// Code which is called from interrupts must be in IRAM
#define FREERTOS_PORT_ISR_ATTR IRAM_ATTR

namespace os::freertos_port
{

inline TaskHandle_t
CreateStaticTask(TaskFunction_t function,
                 const char* name,
                 uint32_t stack_size,
                 void* arg,
                 UBaseType_t priority,
                 StackType_t* stack,
                 StaticTask_t* tcb,
                 ThreadCore core)
{
    return xTaskCreateStaticPinnedToCore(
        function, name, stack_size, arg, priority, stack, tcb, std::to_underlying(core));
}

// Zeroed memory
inline void*
AllocFastMem(size_t alignment, size_t size)
{
    return heap_caps_aligned_calloc(alignment, 1, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

// Zeroed memory, in PSRAM
inline void*
AllocSlowMem(size_t alignment, size_t size)
{
    return heap_caps_aligned_calloc(alignment, 1, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

inline void
FreeMem(void* ptr)
{
    heap_caps_free(ptr);
}

inline void
ResetDevice()
{
    esp_restart();
}

} // namespace os::freertos_port
