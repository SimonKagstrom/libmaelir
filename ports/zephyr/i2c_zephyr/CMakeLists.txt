# Needs CONFIG_I2C and CONFIG_I2C_RTIO
add_library(i2c_zephyr EXCLUDE_FROM_ALL
    i2c_zephyr.cc
)

target_include_directories(i2c_zephyr
PUBLIC
    include
)

target_link_libraries(i2c_zephyr
PUBLIC
    libmaelir_interface
    os
)
