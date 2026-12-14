#include "wakeup_histogram_enabler.hh"

WakeupHistogramEnabler::WakeupHistogramEnabler(ApplicationState& state,
                                               hal::IWakeupHistogram& histogram)
    : m_state(state)
    , m_histogram(histogram)
    , m_clock_listener(m_state.AttachListener<AS::clock>(*this))
{
}

std::optional<milliseconds>
WakeupHistogramEnabler::OnActivation()
{
    const auto utc = m_state.Get<AS::clock>();
    if (utc == 0)
    {
        // Not yet known
        return std::nullopt;
    }

    // The timezone comes with the first network time, before the clock is set
    m_histogram.Enable(utc + static_cast<uint32_t>(m_state.Get<AS::timezone>() * 60));

    // Removed by the job pool after this activation
    Stop();

    return std::nullopt;
}
