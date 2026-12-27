add_library(freertos_port_esp32 INTERFACE)

target_include_directories(freertos_port_esp32
INTERFACE
    include
)

target_link_libraries(freertos_port_esp32
INTERFACE
    idf::esp_system
    idf::freertos
)
