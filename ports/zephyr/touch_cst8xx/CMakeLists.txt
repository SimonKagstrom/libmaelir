# Needs CONFIG_INPUT_CST8XX, CONFIG_I2C and CONFIG_PM_DEVICE
add_library(touch_cst8xx EXCLUDE_FROM_ALL
    touch_cst8xx.cc
)

target_include_directories(touch_cst8xx
PUBLIC
    include
)

target_link_libraries(touch_cst8xx
PUBLIC
    touch_zephyr
)
