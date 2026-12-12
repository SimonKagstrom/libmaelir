add_library(kx022 EXCLUDE_FROM_ALL
    kx022.cc
)

target_include_directories(kx022
PUBLIC
    include
)

target_link_libraries(kx022
PUBLIC
    libmaelir_interface
)
