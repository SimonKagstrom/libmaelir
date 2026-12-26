add_library(track_file EXCLUDE_FROM_ALL
    track_file.cc
)

target_link_libraries(track_file
PUBLIC
    filesystem
    libmaelir_interface
)

target_include_directories(track_file
PUBLIC
    include
)
