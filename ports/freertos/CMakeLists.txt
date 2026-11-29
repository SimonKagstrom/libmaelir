# The platform provides freertos_port.hh via the freertos_port alias

if(IDF_TARGET_ARCH STREQUAL "xtensa")
    # Avoid unsupported relocations for IRAM code on xtensa (esp-idf)
    set_source_files_properties(semaphore_freertos.cc
    PROPERTIES
        COMPILE_OPTIONS "-mtext-section-literals;-fno-jump-tables;-fno-tree-switch-conversion"
    )
endif()

add_library(os_freertos EXCLUDE_FROM_ALL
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
