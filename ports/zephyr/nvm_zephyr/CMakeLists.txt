# Needs CONFIG_ZMS (and CONFIG_FLASH_MAP), and a flash partition of its own
add_library(nvm_zephyr EXCLUDE_FROM_ALL
    nvm_zephyr.cc
)

target_include_directories(nvm_zephyr
PUBLIC
    include
)

target_link_libraries(nvm_zephyr
PUBLIC
    libmaelir_interface
)
