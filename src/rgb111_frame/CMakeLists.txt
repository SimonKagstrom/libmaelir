add_library(rgb111_frame INTERFACE)

target_include_directories(rgb111_frame
INTERFACE
    include
)

target_link_libraries(rgb111_frame
INTERFACE
    etl::etl
    libmaelir_interface
)
