#include "hourly_histogram_enabler.hh"

HourlyHistogramEnabler::HourlyHistogramEnabler(ApplicationState& state, Histograms histograms)
    : m_state(state)
    , m_histograms(std::move(histograms))
    , m_clock_listener(m_state.AttachListener<AS::clock>(*this))
{
}

std::optional<milliseconds>
HourlyHistogramEnabler::OnActivation()
{
    const auto utc = m_state.Get<AS::clock>();
    if (utc == 0)
    {
        // Not yet known
        return std::nullopt;
    }

    // The timezone comes with the first network time, before the clock is set
    const auto local = utc + static_cast<uint32_t>(m_state.Get<AS::timezone>() * 60);
    for (auto& histogram : m_histograms)
    {
        histogram.get().Enable(local);
    }

    // Removed by the job pool after this activation
    Stop();

    return std::nullopt;
}
