#pragma once

#include "hal/i_voltmeter.hh"
#include "time.hh"

#include <zephyr/drivers/adc.h>

class AdcVoltmeterZephyr : public hal::IVoltmeter
{
public:
    /**
     * @brief Construct from a devicetree ADC channel, e.g. ADC_DT_SPEC_GET_BY_NAME(node, name)
     *
     * Sets up the channel from its devicetree node (gain, reference, acquisition time etc).
     * With runtime PM, the ADC is only resumed during a read.
     *
     * Not thread-safe: use one instance per thread. Separate instances may share an ADC.
     *
     * @param adc the ADC channel
     */
    explicit AdcVoltmeterZephyr(const adc_dt_spec& adc);

    std::optional<uint32_t> ReadMillivolts() final;

private:
    const adc_dt_spec m_adc;
    // The last offset calibration
    milliseconds m_last_calibration;
};
