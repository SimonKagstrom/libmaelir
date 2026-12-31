add_subdirectory(application_state)
add_subdirectory(base_thread)
add_subdirectory(ble_connection)
add_subdirectory(bresenham)
add_subdirectory(button_debouncer)
add_subdirectory(clock_handler)
add_subdirectory(cohen_sutherland)
add_subdirectory(disk_volume_handler)
add_subdirectory(displays)
add_subdirectory(filesystem)
add_subdirectory(gadget_bridge)
add_subdirectory(geographic_brightness_controller)
add_subdirectory(hourly_histogram)
add_subdirectory(https_client)
add_subdirectory(job_pool_thread)
add_subdirectory(json_object)
add_subdirectory(kx022)
add_subdirectory(nmea_parser)
add_subdirectory(opportunistic_semaphore)
add_subdirectory(os)
add_subdirectory(ota_updater)
add_subdirectory(painter)
add_subdirectory(post_office)
add_subdirectory(pwm_display_brightness)
add_subdirectory(rgb111_frame)
add_subdirectory(rotary_encoder)
add_subdirectory(std_filesystem)
add_subdirectory(timer_manager)
add_subdirectory(track_file)
add_subdirectory(ui_menu)


add_library(libmaelir_interface INTERFACE)

target_include_directories(libmaelir_interface INTERFACE
    include
)

target_link_libraries(libmaelir_interface INTERFACE
    etl::etl
    fmt::fmt
    # Target-specific parts, e.g., debug_assert.hh. An alias to libmaelir_target_esp32,
    # libmaelir_target_host or libmaelir_target_unittest
    libmaelir_target
)
