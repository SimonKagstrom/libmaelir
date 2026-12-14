#pragma once

#include "application_state.hh"
#include "hal/i_wakeup_histogram.hh"
#include "pooled_thread_base.hh"

/**
 * @brief Enables the wakeup histogram when AS::clock is first known, and then exits
 *
 * A debug feature, so only attach it to a job pool when the histogram is used.
 */
class WakeupHistogramEnabler : public PooledThreadBase
{
public:
    WakeupHistogramEnabler(ApplicationState& state, hal::IWakeupHistogram& histogram);

private:
    std::optional<milliseconds> OnActivation() final;

    ApplicationState& m_state;
    hal::IWakeupHistogram& m_histogram;
    ListenerCookie m_clock_listener;
};
