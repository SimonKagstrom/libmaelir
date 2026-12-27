# Needs CONFIG_IMG_MANAGER (i.e., MCUboot), and mcumgr over Bluetooth with the image group and its
# upload check and status hooks
add_library(ota_updater_mcumgr_zephyr EXCLUDE_FROM_ALL
    ota_updater_mcumgr_zephyr.cc
)

target_include_directories(ota_updater_mcumgr_zephyr
PUBLIC
    include
)

target_link_libraries(ota_updater_mcumgr_zephyr
PUBLIC
    ble_server_zephyr
    libmaelir_interface
    os
PRIVATE
    idle_watchdog_zephyr
    # From Zephyr, for the MCUboot headers
    MCUBOOT_BOOTUTIL
)
