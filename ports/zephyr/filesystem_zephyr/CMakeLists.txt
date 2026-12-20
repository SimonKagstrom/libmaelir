# Needs CONFIG_FILE_SYSTEM and a mounted filesystem, e.g., CONFIG_FILE_SYSTEM_LITTLEFS with an
# automounted fstab entry
add_library(filesystem_zephyr EXCLUDE_FROM_ALL
    filesystem_zephyr.cc
)

target_link_libraries(filesystem_zephyr
PUBLIC
    filesystem_interface
PRIVATE
    filesystem_common
)
