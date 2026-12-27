add_library(ble_connection EXCLUDE_FROM_ALL
    ble_connection.cc
)

target_include_directories(ble_connection
PUBLIC
    include
)

target_link_libraries(ble_connection
PUBLIC
    application_state
    job_pool_thread
    libmaelir_interface
PRIVATE
    bluetooth_application_state
)
