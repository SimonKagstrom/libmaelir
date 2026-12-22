add_library(display_176x176 INTERFACE)

target_include_directories(display_176x176
INTERFACE
    display_176x176
)


add_library(display_480x480 INTERFACE)

target_include_directories(display_480x480
INTERFACE
    display_480x480
)


add_library(display_800x800 INTERFACE)

target_include_directories(display_800x800
INTERFACE
    display_800x800
)


add_library(display_480x800 INTERFACE)

target_include_directories(display_480x800
INTERFACE
    display_480x800
)


add_library(display_800x480 INTERFACE)

target_include_directories(display_800x480
INTERFACE
    display_800x480
)


foreach(display display_176x176 display_480x480 display_480x800 display_800x480 display_800x800)
    target_link_libraries(${display} INTERFACE libmaelir_interface)
endforeach()
