# Needs CONFIG_SPI, CONFIG_GPIO and CONFIG_PWM, but not Zephyr's own driver for the LCD (CONFIG_LPM013M126)
add_library(display_lpm013m126 EXCLUDE_FROM_ALL
    display_lpm013m126.cc
)

target_include_directories(display_lpm013m126
PUBLIC
    include
)

target_link_libraries(display_lpm013m126
PUBLIC
    libmaelir_interface
    rgb111_frame
)
