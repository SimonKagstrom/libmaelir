# Added after find_package(Zephyr). The application applies the Zephyr compile flags to all
# targets first, with link_libraries(zephyr_interface)

add_subdirectory(../.. libmaelir)

add_subdirectory(adc_voltmeter_zephyr)
add_subdirectory(ble_server_zephyr)
add_subdirectory(display_lpm013m126)
add_subdirectory(filesystem_zephyr)
add_subdirectory(gpio_zephyr)
add_subdirectory(i2c_zephyr)
add_subdirectory(idle_watchdog_zephyr)
add_subdirectory(libmaelir_target_zephyr)
add_subdirectory(nvm_zephyr)
add_subdirectory(os)
add_subdirectory(ota_updater_mcumgr_zephyr)
add_subdirectory(pwm_zephyr)
add_subdirectory(touch_cst8xx)
add_subdirectory(touch_zephyr)
add_subdirectory(uart_zephyr)
add_subdirectory(wakeup_histogram_zephyr)

add_library(libmaelir_target ALIAS libmaelir_target_zephyr)
add_library(os_implementation ALIAS os_zephyr)
