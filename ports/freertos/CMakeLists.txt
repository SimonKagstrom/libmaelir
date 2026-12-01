# The platform provides freertos_port.hh via the freertos_port alias

if(IDF_TARGET_ARCH STREQUAL "xtensa")
    # Avoid unsupported relocations for IRAM code on xtensa (esp-idf)
    set_source_files_properties(semaphore_freertos.cc
    PROPERTIES
        COMPILE_OPTIONS "-mtext-section-literals;-fno-jump-tables;-fno-tree-switch-conversion"
    )
endif()

add_library(os_freertos EXCLUDE_FROM_ALL
    mutex_freertos.cc
    os_implementation_freertos.cc
    semaphore_freertos.cc
)

target_include_directories(os_freertos
PUBLIC
    include
)

target_link_libraries(os_freertos
PUBLIC
    freertos_port
    base_thread
    timer_manager
)

# The FreeRTOS headers for etl come from the platform
target_compile_definitions(etl
INTERFACE
    ETL_TARGET_OS_FREERTOS
)

target_link_libraries(etl
INTERFACE
    freertos_port
)
