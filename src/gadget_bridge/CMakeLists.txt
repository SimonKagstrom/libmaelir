add_library(gadget_bridge EXCLUDE_FROM_ALL
    gadget_bridge.cc
    gadget_bridge_protocol.cc
    gadget_bridge_transport.cc
)

target_include_directories(gadget_bridge
PUBLIC
    include
)

target_link_libraries(gadget_bridge
PUBLIC
    application_state
    job_pool_thread
    libmaelir_interface
    # An alias to the application's messages, which must include GadgetBridgeMessages
    messages
    nlohmann_json::nlohmann_json
    post_office
)
