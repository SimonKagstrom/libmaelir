add_library(cohen_sutherland INTERFACE)

target_include_directories(cohen_sutherland
INTERFACE
    include
)

target_link_libraries(cohen_sutherland
INTERFACE
    display_properties
    libmaelir_interface
)
