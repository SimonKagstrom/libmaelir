include(../cmake/generate_application_state.cmake)

# The common parameters, a base for the application's state. See generate_application_state()
declare_application_state(libmaelir_application_state
    FILES
        parameters_common.yml
        application_state_common.yml
)

target_link_libraries(libmaelir_application_state
INTERFACE
    libmaelir_interface
)

target_include_directories(libmaelir_application_state
INTERFACE
    include
)

# Linked by gadget_bridge (and what else uses its parameters), which adds it to the state
declare_application_state(libmaelir_gadget_bridge_application_state
    FILES
        gadget_bridge.yml
)

target_include_directories(libmaelir_gadget_bridge_application_state
INTERFACE
    include
)
