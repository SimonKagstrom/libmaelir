add_library(sdcard_esp32 EXCLUDE_FROM_ALL
    sdcard_esp32.cc
)

target_include_directories(sdcard_esp32
PUBLIC
    include
)

target_link_libraries(sdcard_esp32
PUBLIC
    idf::esp_driver_gpio
    idf::fatfs
    idf::sdmmc
    idf::vfs
    libmaelir_interface
)
