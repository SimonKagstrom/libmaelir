# The hal::WakeupHistogram() singleton, as a fake
add_library(wakeup_histogram_qt EXCLUDE_FROM_ALL
    wakeup_histogram_qt.cc
)

target_link_libraries(wakeup_histogram_qt
PUBLIC
    libmaelir_interface
)
