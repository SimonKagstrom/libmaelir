# Needs CONFIG_DYNAMIC_THREAD_ALLOC and a heap (CONFIG_HEAP_MEM_POOL_SIZE) for the thread stacks,
# and CONFIG_REBOOT if os::ResetDevice() is used
add_library(os_zephyr EXCLUDE_FROM_ALL
    mutex_zephyr.cc
    os_implementation_zephyr.cc
    reset_zephyr.cc
    semaphore_zephyr.cc
    shared_ptr_zephyr.cc
)

target_include_directories(os_zephyr
PUBLIC
    include
)

target_link_libraries(os_zephyr
PUBLIC
    # Zephyr links libkernel.a before the application libraries, so it's needed again after this
    kernel
    libmaelir_interface
)
