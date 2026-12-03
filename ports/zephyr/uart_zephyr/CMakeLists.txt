# Needs CONFIG_SERIAL and CONFIG_UART_ASYNC_API
add_library(uart_zephyr EXCLUDE_FROM_ALL
    uart_zephyr.cc
)

target_include_directories(uart_zephyr
PUBLIC
    include
)

target_link_libraries(uart_zephyr
PUBLIC
    libmaelir_interface
    os
)
