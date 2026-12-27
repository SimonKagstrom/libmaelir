add_library(geographic_brightness_controller EXCLUDE_FROM_ALL
    geographic_brightness_controller.cc
    sun_elevation.cc
)

target_include_directories(geographic_brightness_controller
PUBLIC
    include
)

target_link_libraries(geographic_brightness_controller
PUBLIC
    application_state
    job_pool_thread
PRIVATE
    brightness_application_state
    gps_application_state
)
