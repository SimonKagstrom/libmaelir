#pragma once

#include "event_notifier.hh"
#include "time.hh"
#include "timer_manager.hh"

#include <atomic>
#include <optional>
#include <variant>

class JobPoolThread;

class PooledThreadBase : public IEventNotifier
{
public:
    friend class JobPoolThread;

    PooledThreadBase();
    virtual ~PooledThreadBase() = default;

    virtual void OnStartup()
    {
    }

    virtual std::optional<milliseconds> OnActivation() = 0;

    auto& GetNotifier()
    {
        return *this;
    }

    os::TimerManager& GetTimerManager()
    {
        return m_timer_manager;
    }

    void Awake();

    bool AwakeFromIsr();

protected:
    auto StartTimer(
        milliseconds timeout, std::function<std::optional<milliseconds>()> on_timeout = []() {
            return std::optional<milliseconds>();
        })
    {
        return m_timer_manager.StartTimer(timeout, on_timeout);
    }

    /**
     * @brief Defer the execution of a function.
     *
     * @param deferred_job the function to execute
     *
     * @return a handle to the started job
     */
    os::TimerHandle Defer(std::function<std::optional<milliseconds>()> deferred_job)
    {
        return m_timer_manager.Defer(std::move(deferred_job));
    }

    void Stop();

private:
    // Used by the JobPoolThread. Either nullopt -> wait forever, 0ms -> run again or > 0ms -> wait for the specified duration
    std::optional<milliseconds> RunLoop();

    // From IEventNotifier
    void Notify() final;
    bool NotifyFromIsr() final;

    os::TimerManager m_timer_manager;
    // Set when attached, but notifications can come from other threads before that
    std::atomic<JobPoolThread*> m_job_pool_thread {nullptr};
    uint8_t m_thread_id {255};

    std::atomic<bool> m_awake {false};

    bool m_detached {false};
};
