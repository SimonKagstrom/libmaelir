add_library(disk_volume_handler EXCLUDE_FROM_ALL
    disk_volume_handler.cc
)

target_include_directories(disk_volume_handler
PUBLIC
    include
)

target_link_libraries(disk_volume_handler
PUBLIC
    application_state
    job_pool_thread
    libmaelir_interface
PRIVATE
    disk_volume_application_state
)
