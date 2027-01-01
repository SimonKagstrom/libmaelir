cmake_minimum_required (VERSION 3.21)
project (maelir_unittest LANGUAGES CXX C ASM)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 23)

add_compile_options(-Wall)

# Enable sanitizers in debug builds
add_compile_options(-fsanitize=address,undefined -g)
add_link_options(-fsanitize=address,undefined -g)

enable_testing()

add_subdirectory(.. libmaelir_unittest)
add_subdirectory(libmaelir_target_unittest)

add_library(libmaelir_target ALIAS libmaelir_target_unittest)

# The parameters for test_application_state.cc, added to the state by linking it below
declare_application_state(libmaelir_unittest_parameters
    FILES
        unittest_parameters.yml
        unittest_parameters_extension.yml
)
target_include_directories(libmaelir_unittest_parameters
INTERFACE
    include
)

# Only the common state, and what the tests link (below), and messages. When built from an
# application's unittests, the application's are used instead (which must include the messages)
if(NOT TARGET generated_application_state)
    generate_application_state(libmaelir_unittest_application_state
        BASE
            common_application_state
    )
    add_library(generated_application_state ALIAS libmaelir_unittest_application_state)
endif()
application_state_programs(generated_application_state unittest_libmaelir)
if(NOT TARGET messages)
    add_library(messages ALIAS unittest_all_messages)
endif()
# Applications define it themselves, but possibly later
if(PROJECT_IS_TOP_LEVEL)
    add_library(filesystem_implementation ALIAS mock_filesystem)
endif()

generate_state_machine(lamp_state_machine_base lamp_state_machine.md)

# Also tests INvm, which it implements. Plain C++, so it builds here too
if(NOT TARGET nvm_host)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../ports/qt/nvm_host nvm_host)
endif()
# Same here
if(NOT TARGET ota_updater_host)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../ports/qt/ota_updater_host ota_updater_host)
endif()

add_executable(unittest_libmaelir
    main.cc
    gadget_bridge/test_gadget_bridge.cc
    gadget_bridge/test_gadget_bridge_calendar.cc
    gadget_bridge/test_gadget_bridge_calls.cc
    gadget_bridge/test_gadget_bridge_device.cc
    gadget_bridge/test_gadget_bridge_navigation.cc
    gadget_bridge/test_gadget_bridge_notifications.cc
    gadget_bridge/test_gadget_bridge_tracks.cc
    gadget_bridge/test_gadget_bridge_weather.cc
    test_active_time_recorder.cc
    test_application_state.cc
    test_application_state_orphans.cc
    test_ble_connection.cc
    test_calendar.cc
    test_clock_handler.cc
    test_cohen_sutherland.cc
    test_disk_volume_handler.cc
    test_distance_string.cc
    test_filesystem.cc
    test_geographic_brightness_controller.cc
    test_hourly_histogram.cc
    test_hourly_histogram_enabler.cc
    test_json_object.cc
    test_kx022.cc
    test_nmea_parser.cc
    test_nvm_host.cc
    test_nvm_key_name.cc
    test_opportunistic_scheduler.cc
    test_ota_updater.cc
    test_ota_updater_host.cc
    test_painter.cc
    test_power_lock.cc
    test_pwm_display_brightness.cc
    test_rgb111_frame.cc
    test_job_pool_thread.cc
    test_listener_cookie.cc
    test_shared_ptr.cc
    test_state_machine.cc
    test_time_string.cc
    test_timer_manager.cc
    test_track_file.cc
    test_post_office.cc
    test_weather.cc
)

target_link_libraries(unittest_libmaelir
    application_state
    base_thread
    # Also used directly by the tests, e.g., AS::battery for GadgetBridge
    battery_application_state
    ble_connection
    clock_handler
    cohen_sutherland
    disk_volume_handler
    doctest::doctest
    gadget_bridge
    geographic_brightness_controller
    gps_application_state
    hourly_histogram
    hourly_histogram_threads
    job_pool_thread
    json_object
    kx022
    lamp_state_machine_base
    libmaelir_unittest_parameters
    mock_filesystem
    nmea_parser
    nvm_host
    opportunistic_semaphore
    os_unittest
    ota_application_state
    ota_updater
    ota_updater_host
    painter
    post_office
    pwm_display_brightness
    rgb111_frame
    timer_manager
    track_file
    trompeloeil::trompeloeil
    unittest_messages
    wifi_application_state
)
add_test(NAME unittest_libmaelir COMMAND unittest_libmaelir)

# The same filesystem tests, but for the real filesystem (in a temporary directory). A separate
# executable, since it implements the same classes as the in-memory one above
add_executable(unittest_std_filesystem
    main.cc
    test_std_filesystem.cc
)

target_link_libraries(unittest_std_filesystem
    doctest::doctest
    std_filesystem
)
add_test(NAME unittest_std_filesystem COMMAND unittest_std_filesystem)
