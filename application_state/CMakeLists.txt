include(../cmake/generate_application_state.cmake)

# The types used in the states, e.g., GpsData
add_library(application_state_types INTERFACE)

target_include_directories(application_state_types
INTERFACE
    include
)

target_link_libraries(application_state_types
INTERFACE
    libmaelir_interface
)

# The base of the application's state. The others are added by linking them from the modules
# which use them (or from the application), see src/application_state/README.md. The parameters
# of those not linked are orphans
declare_application_state(common_application_state LINK application_state_types FILES common.yml)

declare_application_state(battery_application_state LINK application_state_types FILES battery.yml)
declare_application_state(bluetooth_application_state LINK application_state_types FILES bluetooth.yml)
declare_application_state(brightness_application_state LINK application_state_types FILES brightness.yml)
declare_application_state(disk_volume_application_state LINK application_state_types FILES disk_volume.yml)
declare_application_state(gadget_bridge_application_state LINK application_state_types FILES gadget_bridge.yml)
declare_application_state(gps_application_state LINK application_state_types FILES gps.yml)
declare_application_state(ota_application_state LINK application_state_types FILES ota.yml)
declare_application_state(wifi_application_state LINK application_state_types FILES wifi.yml)
