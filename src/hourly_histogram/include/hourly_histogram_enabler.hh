#pragma once

#include "application_state.hh"
#include "i_hourly_histogram.hh"
#include "pooled_thread_base.hh"

#include <functional>
#include <vector>

/**
 * @brief Enables hourly histograms when AS::clock is first known, and then exits
 *
 * A debug feature, so only attach it to a job pool when the histograms are used.
 */
class HourlyHistogramEnabler : public PooledThreadBase
{
public:
    using Histograms = std::vector<std::reference_wrapper<IHourlyHistogram>>;

    HourlyHistogramEnabler(ApplicationState& state, Histograms histograms);

private:
    std::optional<milliseconds> OnActivation() final;

    ApplicationState& m_state;
    Histograms m_histograms;
    ListenerCookie m_clock_listener;
};
