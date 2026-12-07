# Needs CONFIG_BT, CONFIG_BT_PERIPHERAL, CONFIG_BT_GATT_DYNAMIC_DB and CONFIG_BT_DEVICE_NAME_DYNAMIC
add_library(ble_server_zephyr EXCLUDE_FROM_ALL
    ble_server_zephyr.cc
)

target_include_directories(ble_server_zephyr
PUBLIC
    include
)

target_link_libraries(ble_server_zephyr
PUBLIC
    libmaelir_interface
    os
)
