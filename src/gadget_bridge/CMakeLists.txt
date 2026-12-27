add_library(gadget_bridge EXCLUDE_FROM_ALL
    gadget_bridge.cc
    gadget_bridge_calendar.cc
    gadget_bridge_calls.cc
    gadget_bridge_device.cc
    gadget_bridge_navigation.cc
    gadget_bridge_notifications.cc
    gadget_bridge_parse.cc
    gadget_bridge_protocol.cc
    gadget_bridge_sender.cc
    gadget_bridge_tracks.cc
    gadget_bridge_transport.cc
    gadget_bridge_weather.cc
)

target_include_directories(gadget_bridge
PUBLIC
    include
)

target_link_libraries(gadget_bridge
PUBLIC
    application_state
    filesystem
    job_pool_thread
    libmaelir_interface
    # An alias to the application's messages, which must include GadgetBridgeMessages
    json_object
    messages
    post_office
    track_file
PRIVATE
    # Its parameters, added to the application's state. AS::battery is used if present
    bluetooth_application_state
    gadget_bridge_application_state
)
