add_library(wakeup_histogram EXCLUDE_FROM_ALL
    wakeup_histogram.cc
)

target_include_directories(wakeup_histogram
PUBLIC
    include
)

target_link_libraries(wakeup_histogram
PUBLIC
    libmaelir_interface
    os
)


add_library(wakeup_histogram_enabler EXCLUDE_FROM_ALL
    wakeup_histogram_enabler.cc
)

target_include_directories(wakeup_histogram_enabler
PUBLIC
    include
)

target_link_libraries(wakeup_histogram_enabler
PUBLIC
    application_state
    job_pool_thread
)
