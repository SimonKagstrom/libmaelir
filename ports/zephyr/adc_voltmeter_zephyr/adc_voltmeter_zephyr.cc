#include "adc_voltmeter_zephyr.hh"

namespace
{

// The offset drifts with temperature, which changes slowly
constexpr auto kCalibrationInterval = milliseconds(10min);

} // namespace

AdcVoltmeterZephyr::AdcVoltmeterZephyr(const adc_dt_spec& adc)
    : m_adc(adc)
    // An interval before boot (wrapping), so that the first read calibrates
    , m_last_calibration(milliseconds(0) - kCalibrationInterval)
{
    __ASSERT(adc_is_ready_dt(&m_adc), "ADC not ready");

    [[maybe_unused]] auto rv = adc_channel_setup_dt(&m_adc);
    __ASSERT(rv == 0, "ADC channel setup failed: %d", rv);
}

std::optional<uint32_t>
AdcVoltmeterZephyr::ReadMillivolts()
{
    const auto now = os::GetTimeStamp();
    const auto calibrate = now - m_last_calibration >= kCalibrationInterval;

    int16_t raw = 0;
    adc_sequence sequence {
        .buffer = &raw,
        .buffer_size = sizeof(raw),
        // Ignored by drivers without calibration
        .calibrate = calibrate,
    };

    if (adc_sequence_init_dt(&m_adc, &sequence) != 0 || adc_read_dt(&m_adc, &sequence) != 0)
    {
        return std::nullopt;
    }

    if (calibrate)
    {
        m_last_calibration = now;
    }

    auto value = static_cast<int32_t>(raw);
    if (adc_raw_to_millivolts_dt(&m_adc, &value) != 0)
    {
        return std::nullopt;
    }

    // Single-ended reads can be slightly negative from noise
    return value < 0 ? 0 : static_cast<uint32_t>(value);
}
