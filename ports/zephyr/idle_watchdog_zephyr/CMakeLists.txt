# nRF52 only. Needs CONFIG_ARM_ON_ENTER_CPU_IDLE_HOOK, which has to be selected from Kconfig
add_library(idle_watchdog_zephyr EXCLUDE_FROM_ALL
    idle_watchdog_zephyr.cc
)

target_include_directories(idle_watchdog_zephyr
PUBLIC
    include
)

target_link_libraries(idle_watchdog_zephyr
PUBLIC
    application_state
    job_pool_thread
PRIVATE
    ota_application_state
)
