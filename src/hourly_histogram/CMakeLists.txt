add_library(hourly_histogram EXCLUDE_FROM_ALL
    hourly_histogram.cc
)

target_include_directories(hourly_histogram
PUBLIC
    include
)

target_link_libraries(hourly_histogram
PUBLIC
    libmaelir_interface
    os
)


# The threads which enable and add to the histograms. ActiveTimeRecorder is header-only
add_library(hourly_histogram_threads EXCLUDE_FROM_ALL
    hourly_histogram_enabler.cc
)

target_include_directories(hourly_histogram_threads
PUBLIC
    include
)

target_link_libraries(hourly_histogram_threads
PUBLIC
    application_state
    job_pool_thread
)
