add_library(painter EXCLUDE_FROM_ALL
    painter.cc
)

target_link_libraries(painter
PUBLIC
    display_properties
    libmaelir_interface
    lvgl
    os
    bresenham
)

target_include_directories(painter
PUBLIC
    include
)
