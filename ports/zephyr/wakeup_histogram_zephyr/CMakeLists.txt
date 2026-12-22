# The hal::WakeupHistogram() singleton, added to from the idle hook. Needs CONFIG_TRACING and
# CONFIG_TRACING_USER, and a single core
add_library(wakeup_histogram_zephyr EXCLUDE_FROM_ALL
    wakeup_histogram_zephyr.cc
)

target_link_libraries(wakeup_histogram_zephyr
PUBLIC
    hourly_histogram
)
