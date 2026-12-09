# Needs CONFIG_ADC
add_library(adc_voltmeter_zephyr EXCLUDE_FROM_ALL
    adc_voltmeter_zephyr.cc
)

target_include_directories(adc_voltmeter_zephyr
PUBLIC
    include
)

target_link_libraries(adc_voltmeter_zephyr
PUBLIC
    libmaelir_interface
    os
)
