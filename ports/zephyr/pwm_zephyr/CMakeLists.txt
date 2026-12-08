# Needs CONFIG_PWM
add_library(pwm_zephyr EXCLUDE_FROM_ALL
    pwm_zephyr.cc
)

target_include_directories(pwm_zephyr
PUBLIC
    include
)

target_link_libraries(pwm_zephyr
PUBLIC
    libmaelir_interface
)
