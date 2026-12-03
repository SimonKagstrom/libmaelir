# Needs CONFIG_GPIO
add_library(gpio_zephyr EXCLUDE_FROM_ALL
    gpio_zephyr.cc
)

target_include_directories(gpio_zephyr
PUBLIC
    include
)

target_link_libraries(gpio_zephyr
PUBLIC
    libmaelir_interface
)
