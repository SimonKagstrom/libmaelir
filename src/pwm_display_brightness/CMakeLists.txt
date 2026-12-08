add_library(pwm_display_brightness EXCLUDE_FROM_ALL
    pwm_display_brightness.cc
)

target_include_directories(pwm_display_brightness
PUBLIC
    include
)

target_link_libraries(pwm_display_brightness
PUBLIC
    libmaelir_interface
)
