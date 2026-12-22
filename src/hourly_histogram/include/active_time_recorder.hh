#pragma once

#include "application_state.hh"
#include "i_hourly_histogram.hh"
#include "pooled_thread_base.hh"

/**
 * @brief Adds the seconds a bool parameter is true to an hourly histogram
 *
 * While true, the time so far is also added periodically, so that it ends up in about the right
 * hour. Parts of a second are kept for the next time.
 *
 * @tparam Flag the bool parameter, e.g., AS::screen_touch_unlock_armed
 */
template <typename Flag>
class ActiveTimeRecorder : public PooledThreadBase
{
public:
    /// While true, the time so far is added this often
    static constexpr auto kAddPeriod = 1min;

    ActiveTimeRecorder(ApplicationState& state, IHourlyHistogram& histogram)
        : m_state(state)
        , m_histogram(histogram)
        , m_listener(m_state.template AttachListener<Flag>(*this))
    {
    }

private:
    std::optional<milliseconds> OnActivation() final
    {
        const auto now = os::GetTimeStamp();

        if (m_active_since)
        {
            m_unadded += now - *m_active_since;

            if (const auto whole = std::chrono::duration_cast<seconds>(m_unadded); whole > 0s)
            {
                m_histogram.Add(whole.count());
                m_unadded -= whole;
            }
        }

        if (!m_state.template Get<Flag>())
        {
            m_active_since = std::nullopt;
            return std::nullopt;
        }

        m_active_since = now;
        return kAddPeriod;
    }

    ApplicationState& m_state;
    IHourlyHistogram& m_histogram;
    ListenerCookie m_listener;
    // Set while the parameter is true: when the time was last counted
    std::optional<milliseconds> m_active_since;
    // Counted, but less than a second, so not yet added
    milliseconds m_unadded {0};
};
