# Needs CONFIG_INPUT and a touch controller driver
add_library(touch_zephyr EXCLUDE_FROM_ALL
    touch_zephyr.cc
)

target_include_directories(touch_zephyr
PUBLIC
    include
)

target_link_libraries(touch_zephyr
PUBLIC
    etl::etl
    libmaelir_interface
PRIVATE
    display_properties
)
