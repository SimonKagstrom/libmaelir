#include "base_thread.hh"
#include "mock_debug_assert.hh"
#include "mock_time.hh"
#include "test.hh"
#include "thread_fixture.hh"
#include "timer_manager.hh"

#if defined(__SANITIZE_ADDRESS__)
#define TEST_HAS_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define TEST_HAS_ASAN 1
#endif
#endif

#if defined(TEST_HAS_ASAN)
#include <sanitizer/lsan_interface.h>
#endif

using namespace os;

namespace
{

// Leak on purpose, without LeakSanitizer reporting it
template <typename T>
void
IntentionallyLeak(std::unique_ptr<T> object)
{
    [[maybe_unused]] auto raw = object.release();

#if defined(TEST_HAS_ASAN)
    __lsan_ignore_object(raw);
#endif
}

class MockCallback
{
public:
    MAKE_MOCK0(OnTimeout, void());
};

class Fixture : public TimeFixture
{
};

// A thread which starts a timer (without a callback) on the first activation
class TimerThread : public os::BaseThread
{
public:
    bool timer_seen_expired {false};

private:
    std::optional<milliseconds> OnActivation() final
    {
        if (!m_timer)
        {
            m_timer = StartTimer(1s);
        }
        else if (m_timer->IsExpired())
        {
            timer_seen_expired = true;
        }

        return std::nullopt;
    }

    TimerHandle m_timer;
};

class ThreadTimerFixture : public ThreadFixture
{
public:
    ThreadTimerFixture()
    {
        SetThread(&thread);
        thread.Start("timer_thread");
    }

    TimerThread thread;
};

} // namespace

TEST_SUITE_BEGIN("timer_manager");


TEST_CASE_FIXTURE(Fixture, "the timer manager is empty by default")
{
    TimerManager manager(m_sem);

    REQUIRE(manager.Expire() == std::nullopt);
}

TEST_CASE_FIXTURE(Fixture, "the timer manager can be filled without adverse effects")
{
    TimerManager manager(m_sem);

    std::vector<TimerHandle> timers;

    for (auto i = 0; i < kMaxTimers; i++)
    {
        auto t = manager.StartTimer(milliseconds(i + 1), []() { return std::nullopt; });
        REQUIRE(t);

        timers.push_back(std::move(t));
    }
    REQUIRE(manager.Expire() == 1ms);

    auto next = manager.StartTimer(1s, []() { return std::nullopt; });
    REQUIRE(next == nullptr);
    REQUIRE(manager.Expire() == 1ms);

    // Remove one, and make sure it's garbage collected
    WHEN("a timer is removed")
    {
        timers.pop_back();
        manager.Expire();

        THEN("a new one can be added")
        {
            // Then a new one can be added
            next = manager.StartTimer(1s, []() { return std::nullopt; });
            REQUIRE(next);
        }
    }

    WHEN("the first timer expires")
    {
        AdvanceTime(1ms);
        manager.Expire();

        THEN("a new one can be added")
        {
            next = manager.StartTimer(1s, []() { return std::nullopt; });
            REQUIRE(next);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "a job is deferred to the next expiry")
{
    TimerManager manager(m_sem);
    MockCallback cb;

    // Not called here, since there is no expectation yet
    auto job = manager.Defer([&cb]() {
        cb.OnTimeout();
        return std::nullopt;
    });
    REQUIRE(job);

    WHEN("the timers are expired, without any time passing")
    {
        REQUIRE_CALL(cb, OnTimeout());
        manager.Expire();

        THEN("it's run once, and the thread is awoken")
        {
            CHECK(job->IsExpired());
            CHECK(m_sem.try_acquire());
            CHECK(manager.Expire() == std::nullopt);
        }
    }

    WHEN("the handle is released")
    {
        job = nullptr;

        THEN("it's never run")
        {
            CHECK(manager.Expire() == std::nullopt);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "a timer can be restarted many times between expiries")
{
    TimerManager manager(m_sem);
    MockCallback cb;

    TimerHandle timer;

    // More restarts than there are timers, without Expire() in between
    for (auto i = 0; i < kMaxTimers * 3; i++)
    {
        timer = manager.StartTimer(10ms, [&cb]() {
            cb.OnTimeout();
            return std::nullopt;
        });
        REQUIRE(timer);
    }

    THEN("only the last one is active")
    {
        REQUIRE(manager.Expire() == 10ms);

        REQUIRE_CALL(cb, OnTimeout());
        AdvanceTime(10ms);
        REQUIRE(manager.Expire() == std::nullopt);
    }
}

TEST_CASE_FIXTURE(Fixture, "a released timer can be reused without an expiry in between")
{
    TimerManager manager(m_sem);

    std::vector<TimerHandle> timers;

    for (auto i = 0; i < kMaxTimers; i++)
    {
        timers.push_back(manager.StartTimer(milliseconds(i + 1), []() { return std::nullopt; }));
        REQUIRE(timers.back());
    }
    REQUIRE(manager.StartTimer(1s, []() { return std::nullopt; }) == nullptr);

    WHEN("a timer is released")
    {
        // The first one, i.e., the next to expire
        timers.erase(timers.begin());

        THEN("a new one can be added directly")
        {
            auto next = manager.StartTimer(1s, []() { return std::nullopt; });
            REQUIRE(next);
        }

        AND_THEN("the released timer doesn't affect the next expiry")
        {
            REQUIRE(manager.Expire() == 2ms);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "destroying the timer manager with active timers asserts")
{
    auto manager = std::make_unique<TimerManager>(m_sem);
    auto timer =
        std::make_unique<TimerHandle>(manager->StartTimer(10ms, []() { return std::nullopt; }));

    MockAssertHandler asserts;
    REQUIRE_CALL(asserts, OnAssert(_, _, _));

    manager = nullptr;

    // Releasing the handle would access the destroyed manager
    IntentionallyLeak(std::move(timer));
}

TEST_CASE_FIXTURE(Fixture, "destroying the timer manager with only expired timers is OK")
{
    auto manager = std::make_unique<TimerManager>(m_sem);
    auto timer = manager->StartTimer(10ms, []() { return std::nullopt; });

    AdvanceTime(10ms);
    manager->Expire();
    REQUIRE(timer->IsExpired());

    // Without a MockAssertHandler, a failed debug_assert fails the test
    manager = nullptr;
}

TEST_CASE_FIXTURE(Fixture, "an empty timer handle is seen as expired")
{
    TimerHandle timer;

    CHECK_FALSE(timer);
    CHECK(timer == nullptr);
    CHECK(timer->IsExpired());
    CHECK(timer->TimeLeft() == 0ms);
}

TEST_CASE_FIXTURE(Fixture, "a timer handle can be released twice")
{
    TimerManager manager(m_sem);
    MockCallback cb;

    auto timer = manager.StartTimer(10ms, []() { return std::nullopt; });

    WHEN("an active timer is released twice")
    {
        timer = nullptr;
        timer = nullptr;

        THEN("it's cancelled")
        {
            CHECK(timer == nullptr);
            CHECK(manager.Expire() == std::nullopt);
        }
    }

    WHEN("another timer is started between the releases")
    {
        timer = nullptr;
        // Reuses the entry of the released timer
        auto other = manager.StartTimer(20ms, [&cb]() {
            cb.OnTimeout();
            return std::nullopt;
        });
        timer = nullptr;

        THEN("the other timer isn't affected")
        {
            CHECK_FALSE(other->IsExpired());
            CHECK(manager.Expire() == 20ms);

            REQUIRE_CALL(cb, OnTimeout());
            AdvanceTime(20ms);
            CHECK(manager.Expire() == std::nullopt);
            CHECK(other->IsExpired());
        }
    }

    WHEN("an expired timer is released twice, with another timer started in between")
    {
        AdvanceTime(10ms);
        manager.Expire();
        REQUIRE(timer->IsExpired());

        auto other = manager.StartTimer(20ms, []() { return std::nullopt; });
        timer = nullptr;
        timer = nullptr;

        THEN("the other timer isn't affected")
        {
            CHECK_FALSE(other->IsExpired());
            CHECK(manager.Expire() == 20ms);
        }
    }

    WHEN("a timer is released twice from its own callback")
    {
        timer = manager.StartTimer(5ms, [&timer]() {
            timer = nullptr;
            timer = nullptr;
            return 5ms;
        });
        AdvanceTime(5ms);

        THEN("it's cancelled")
        {
            CHECK(manager.Expire() == std::nullopt);
            CHECK(timer == nullptr);
            CHECK(manager.Expire() == std::nullopt);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "a timer handle can be moved")
{
    TimerManager manager(m_sem);
    MockCallback cb;

    auto timer = manager.StartTimer(10ms, [&cb]() {
        cb.OnTimeout();
        return std::nullopt;
    });

    WHEN("the handle of an active timer is moved")
    {
        auto moved = std::move(timer);

        THEN("the old handle is empty, and the new one has the timer")
        {
            CHECK(timer == nullptr);
            REQUIRE(moved);
            CHECK_FALSE(moved->IsExpired());
            CHECK(moved->TimeLeft() == 10ms);
        }

        AND_THEN("the new handle sees the expiry")
        {
            REQUIRE_CALL(cb, OnTimeout());
            AdvanceTime(10ms);
            CHECK(manager.Expire() == std::nullopt);

            CHECK(moved);
            CHECK(moved->IsExpired());
        }

        AND_THEN("releasing the new handle cancels the timer")
        {
            moved = nullptr;
            CHECK(manager.Expire() == std::nullopt);
        }
    }

    WHEN("the handle is moved to the handle of another active timer")
    {
        // Without expectations, so the callback must not be called
        MockCallback replaced_cb;
        auto other = manager.StartTimer(5ms, [&replaced_cb]() {
            replaced_cb.OnTimeout();
            return std::nullopt;
        });

        other = std::move(timer);

        THEN("the other timer is cancelled")
        {
            CHECK(manager.Expire() == 10ms);

            REQUIRE_CALL(cb, OnTimeout());
            AdvanceTime(10ms);
            CHECK(manager.Expire() == std::nullopt);
            CHECK(other->IsExpired());
        }
    }

    WHEN("the handle of an expired timer is moved")
    {
        REQUIRE_CALL(cb, OnTimeout());
        AdvanceTime(10ms);
        manager.Expire();

        auto moved = std::move(timer);

        THEN("it's still expired, but not empty")
        {
            CHECK(timer == nullptr);
            CHECK(moved);
            CHECK(moved->IsExpired());
        }
    }

    WHEN("handles are moved when a vector grows")
    {
        std::vector<TimerHandle> timers;

        timers.push_back(std::move(timer));
        for (auto i = 0; i < 10; i++)
        {
            timers.push_back(manager.StartTimer(20ms));
        }

        THEN("all see the expiry")
        {
            REQUIRE_CALL(cb, OnTimeout());
            AdvanceTime(20ms);
            CHECK(manager.Expire() == std::nullopt);

            for (const auto& cur : timers)
            {
                CHECK(cur->IsExpired());
            }
        }
    }

    WHEN("the handle is moved by the callback of the timer")
    {
        TimerHandle self;
        TimerHandle target;

        self = manager.StartTimer(5ms, [&self, &target]() {
            target = std::move(self);
            return std::nullopt;
        });
        AdvanceTime(5ms);

        THEN("the new handle is seen as expired")
        {
            CHECK(manager.Expire() == 5ms);
            CHECK(self == nullptr);
            CHECK(target);
            CHECK(target->IsExpired());
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "a single shot timer is created")
{
    TimerManager manager(m_sem);
    MockCallback cb;

    auto timer = manager.StartTimer(1s, [&cb]() {
        cb.OnTimeout();
        return std::nullopt;
    });
    REQUIRE(timer);

    THEN("the next expiery is at the timer timeout")
    {
        REQUIRE(manager.Expire() == 1s);
    }

    WHEN("the timer is released")
    {
        timer = nullptr;

        AdvanceTime(1s);
        THEN("no more expiery")
        {
            REQUIRE(manager.Expire() == std::nullopt);
            REQUIRE_FALSE(m_sem.try_acquire());
        }
    }

    WHEN("time advances")
    {
        auto r_cb = NAMED_REQUIRE_CALL(cb, OnTimeout());

        AdvanceTime(1s);
        REQUIRE_FALSE(m_sem.try_acquire());
        auto expire_time = manager.Expire();
        THEN("the timer is invoked")
        {
            REQUIRE(r_cb);
        }
        AND_THEN("the timer is expired")
        {
            REQUIRE(timer->IsExpired());
        }
        AND_THEN("the task is woke")
        {
            REQUIRE(m_sem.try_acquire());
        }

        AND_THEN("since this is a single-shot timer, no more expirey")
        {
            REQUIRE(expire_time == std::nullopt);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the timer handler handles 32-bit wraps")
{
    TimerManager manager(m_sem);
    MockCallback cb;

    SetTime(0xFFFFFFFFms);
    manager.Expire();

    auto timer = manager.StartTimer(2ms, [&cb]() {
        cb.OnTimeout();
        return std::nullopt;
    });
    REQUIRE(timer);
    auto expire_time = manager.Expire();

    THEN("the next expiery is at the timer timeout")
    {
        REQUIRE(expire_time == 2ms);
        REQUIRE(timer->TimeLeft() == 2ms);
    }
    AND_WHEN("the time advances")
    {
        AdvanceTime(1ms);
        REQUIRE(manager.Expire() == 1ms);
        REQUIRE(timer->TimeLeft() == 1ms);

        auto r_cb = NAMED_REQUIRE_CALL(cb, OnTimeout());
        AdvanceTime(1ms);
        expire_time = manager.Expire();

        THEN("expiery is as expected")
        {
            r_cb = nullptr;
            REQUIRE(expire_time == std::nullopt);
            REQUIRE(timer->TimeLeft() == 0ms);
        }
    }
}


TEST_CASE_FIXTURE(Fixture, "a single shot timer is recreated after timeout")
{
    TimerManager manager(m_sem);
    MockCallback cb;

    auto timer = manager.StartTimer(1s, [&cb]() {
        cb.OnTimeout();
        return std::nullopt;
    });
    REQUIRE(timer);

    WHEN("time advances")
    {
        auto r_cb = NAMED_REQUIRE_CALL(cb, OnTimeout());

        AdvanceTime(1s);
        auto expire_time = manager.Expire();
        THEN("the timer is invoked")
        {
            REQUIRE(r_cb);
            REQUIRE(timer->IsExpired());
            REQUIRE(expire_time == std::nullopt);
        }
        timer = nullptr;

        AND_WHEN("another timer is created afterwards")
        {
            AdvanceTime(10s);

            timer = manager.StartTimer(200ms, [&cb]() {
                cb.OnTimeout();
                return std::nullopt;
            });
            REQUIRE(manager.Expire() == 200ms);
            REQUIRE(timer);

            THEN("it also expires after a while")
            {
                AdvanceTime(100ms);

                REQUIRE(manager.Expire() == 100ms);
                REQUIRE_CALL(cb, OnTimeout());
                AdvanceTime(100ms);
                REQUIRE(manager.Expire() == std::nullopt);
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "a periodic timer is created")
{
    TimerManager manager(m_sem);
    MockCallback cb;

    auto timer = manager.StartTimer(1s, [&cb]() {
        cb.OnTimeout();
        return 100ms;
    });
    REQUIRE(timer);

    AdvanceTime(800ms);
    REQUIRE(manager.Expire() == 200ms);
    REQUIRE(timer->TimeLeft() == 200ms);
    WHEN("the initial time has passed")
    {
        auto r_cb = NAMED_REQUIRE_CALL(cb, OnTimeout());

        AdvanceTime(200ms);
        auto expire_time = manager.Expire();

        THEN("the callback timer is invoked")
        {
            REQUIRE(r_cb);
        }
        AND_THEN("the next timer is the period")
        {
            REQUIRE(expire_time == 100ms);
            REQUIRE(timer->TimeLeft() == 100ms);
        }

        AND_THEN("the periodic timer is invoked after the period")
        {
            r_cb = NAMED_REQUIRE_CALL(cb, OnTimeout());
            AdvanceTime(100ms);
            expire_time = manager.Expire();

            REQUIRE(r_cb);
            REQUIRE(expire_time == 100ms);

            AdvanceTime(50ms);
            expire_time = manager.Expire();
            REQUIRE(expire_time == 50ms);
            REQUIRE(timer->TimeLeft() == 50ms);
        }
    }
}


TEST_CASE_FIXTURE(Fixture, "multiple timers are used")
{
    TimerManager manager(m_sem);
    MockCallback cb0, cb1;

    auto timer0 = manager.StartTimer(1s, [&cb0]() {
        cb0.OnTimeout();
        return 1s;
    });
    REQUIRE(timer0);

    auto timer1 = manager.StartTimer(300ms, [&cb1]() {
        cb1.OnTimeout();
        return std::nullopt;
    });
    REQUIRE(timer1);

    THEN("the first timer that expires is used for the timeout")
    {
        REQUIRE(manager.Expire() == 300ms);
    }

    WHEN("the first timer expires")
    {
        auto r_cb = NAMED_REQUIRE_CALL(cb1, OnTimeout());

        AdvanceTime(300ms);
        auto expire_time = manager.Expire();

        THEN("the first timer is invoked")
        {
            REQUIRE(r_cb);
            REQUIRE(expire_time == 700ms);
        }

        AND_WHEN("the second timer expires")
        {
            r_cb = NAMED_REQUIRE_CALL(cb0, OnTimeout());

            AdvanceTime(700ms);
            expire_time = manager.Expire();

            THEN("the second timer is invoked")
            {
                REQUIRE(r_cb);
                REQUIRE(expire_time == 1s);
            }
        }
    }
}


TEST_CASE_FIXTURE(Fixture, "a timer is released from its own callback")
{
    TimerManager manager(m_sem);

    TimerHandle timer;

    WHEN("a single-shot timer is released from it's callback")
    {
        timer = manager.StartTimer(1s, [&timer]() {
            REQUIRE(timer);
            timer = nullptr;
            return std::nullopt;
        });
        REQUIRE(timer);

        AdvanceTime(1s);
        auto expire_time = manager.Expire();
        THEN("nothing ill happens")
        {
            REQUIRE(expire_time == std::nullopt);
            REQUIRE_FALSE(timer);
            REQUIRE(manager.Expire() == std::nullopt);
        }
    }

    WHEN("a periodic timer is released from it's callback")
    {
        timer = manager.StartTimer(1s, [&timer]() {
            timer = nullptr;
            return 10ms;
        });
        REQUIRE(timer);

        AdvanceTime(1s);
        auto expire_time = manager.Expire();
        THEN("nothing ill happens")
        {
            REQUIRE(expire_time == std::nullopt);
            REQUIRE_FALSE(timer);
            // Now no timers should be active
            REQUIRE(manager.Expire() == std::nullopt);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "timers are expired in order")
{
    TimerManager manager(m_sem);

    unsigned t10_0_order = 0;
    unsigned t20_0_order = 0;

    unsigned t20_1_order = 0;
    unsigned t10_1_order = 0;
    unsigned t15_periodic_order = 0;
    unsigned t20_then_10_periodic_order = 0;

    unsigned order = 1;

    auto t10_0 = manager.StartTimer(10ms, [&order, &t10_0_order]() {
        t10_0_order = order++;
        return std::nullopt;
    });
    auto t20_0 = manager.StartTimer(20ms, [&order, &t20_0_order]() {
        t20_0_order = order++;
        return std::nullopt;
    });

    auto expire_time = manager.Expire();
    REQUIRE(expire_time == 10ms);

    auto t20_periodic = manager.StartTimer(20ms, [&order, &t20_then_10_periodic_order]() {
        t20_then_10_periodic_order = order++;

        // First 20ms, then 10ms
        return 10ms;
    });

    auto t15_periodic = manager.StartTimer(15ms, [&order, &t15_periodic_order]() {
        t15_periodic_order = order++;
        return 15ms;
    });

    auto t20_1 = manager.StartTimer(20ms, [&order, &t20_1_order]() {
        t20_1_order = order++;
        return std::nullopt;
    });
    auto t10_1 = manager.StartTimer(10ms, [&order, &t10_1_order]() {
        t10_1_order = order++;
        return std::nullopt;
    });

    WHEN("time advances past the expiery times")
    {
        // The periodic timer should expire once
        AdvanceTime(25ms);
        expire_time = manager.Expire();

        THEN("all timers expire")
        {
            REQUIRE(expire_time == 10ms);
        }

        AND_THEN("the timers are expired in order")
        {
            REQUIRE(t10_0_order < t20_0_order);
            REQUIRE(t10_0_order < t20_1_order);

            REQUIRE(t10_1_order < t20_0_order);
            REQUIRE(t10_1_order < t20_1_order);

            REQUIRE(t10_0_order < t15_periodic_order);
            REQUIRE(t10_1_order < t15_periodic_order);

            REQUIRE(t15_periodic_order < t20_0_order);
            REQUIRE(t15_periodic_order < t20_1_order);
        }

        AND_WHEN("only perodic timers remain")
        {
            auto t15_before = t15_periodic_order;
            auto t20_then_10_before = t20_then_10_periodic_order;

            AdvanceTime(15ms);
            expire_time = manager.Expire();

            THEN("they also expire in order")
            {
                REQUIRE(t15_periodic_order > t15_before);
                REQUIRE(t20_then_10_periodic_order > t20_then_10_before);

                REQUIRE(t20_then_10_periodic_order < t15_periodic_order);
            }
        }
    }
}


TEST_CASE_FIXTURE(Fixture, "a new timer can be started from the timer callback")
{
    TimerManager manager(m_sem);
    MockCallback cb0, cb1;

    TimerHandle timer1;

    auto timer0 = manager.StartTimer(30ms, [&cb0, &cb1, &timer1, &manager]() {
        cb0.OnTimeout();

        timer1 = manager.StartTimer(20ms, [&cb1]() {
            cb1.OnTimeout();
            return std::nullopt;
        });

        return 30ms;
    });


    WHEN("the first timer expires")
    {
        REQUIRE_CALL(cb0, OnTimeout());
        AdvanceTime(30ms);
        auto expire_time = manager.Expire();

        THEN("the second timer is started")
        {
            REQUIRE(timer1);
            REQUIRE(expire_time == 20ms);
        }

        AND_WHEN("the new timer expires")
        {
            auto r_cb = NAMED_REQUIRE_CALL(cb1, OnTimeout());
            AdvanceTime(20ms);
            expire_time = manager.Expire();

            THEN("the new timer is invoked")
            {
                REQUIRE(r_cb);
                REQUIRE(expire_time == 10ms);
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "timers started from a callback can grow the timer storage")
{
    TimerManager manager(m_sem);

    std::vector<TimerHandle> started;
    auto fired = 0;

    // Two references: Small enough for std::function to store the lambda inline, so the
    // captures would be moved if the storage is reallocated while the callback runs. They are
    // used after each StartTimer()
    auto timer = manager.StartTimer(30ms, [&manager, &started]() {
        while (started.size() < kMaxTimers - 1)
        {
            started.push_back(manager.StartTimer(10ms, []() { return std::nullopt; }));
        }

        return 50ms;
    });
    REQUIRE(timer);

    WHEN("the callback starts timers until all are in use")
    {
        AdvanceTime(30ms);
        auto expire_time = manager.Expire();

        THEN("all of them are started")
        {
            REQUIRE(started.size() == kMaxTimers - 1);
            for (const auto& t : started)
            {
                REQUIRE(t);
            }
            REQUIRE(expire_time == 10ms);
        }

        AND_THEN("the periodic timer keeps its period")
        {
            REQUIRE(timer->TimeLeft() == 50ms);
        }

        AND_THEN("no more timers can be started")
        {
            REQUIRE(manager.StartTimer(1s, []() { return std::nullopt; }) == nullptr);
        }

        AND_WHEN("the new timers expire")
        {
            AdvanceTime(10ms);
            expire_time = manager.Expire();

            THEN("all of them are expired, and the entries can be reused")
            {
                for (const auto& t : started)
                {
                    REQUIRE(t->IsExpired());
                }
                REQUIRE(expire_time == 40ms);

                auto next = manager.StartTimer(5ms, [&fired]() {
                    fired++;
                    return std::nullopt;
                });
                REQUIRE(next);
                REQUIRE(manager.Expire() == 5ms);

                AdvanceTime(5ms);
                manager.Expire();
                REQUIRE(fired == 1);
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "a timer is released from the callback of another timer")
{
    TimerManager manager(m_sem);
    MockCallback cb;

    TimerHandle second;
    auto first = manager.StartTimer(10ms, [&second]() {
        second = nullptr;
        return std::nullopt;
    });
    second = manager.StartTimer(20ms, [&cb]() {
        cb.OnTimeout();
        return std::nullopt;
    });

    WHEN("both expire in the same Expire()")
    {
        FORBID_CALL(cb, OnTimeout());

        AdvanceTime(20ms);
        auto expire_time = manager.Expire();

        THEN("the released timer is not invoked")
        {
            REQUIRE_FALSE(second);
            REQUIRE(expire_time == std::nullopt);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "starting a timer from a callback fails when all are in use")
{
    TimerManager manager(m_sem);

    std::vector<TimerHandle> timers;
    for (auto i = 0; i < kMaxTimers - 1; i++)
    {
        timers.push_back(manager.StartTimer(1s, []() { return std::nullopt; }));
        REQUIRE(timers.back());
    }

    TimerHandle from_callback;
    auto calls = 0;
    auto timer = manager.StartTimer(10ms, [&manager, &from_callback, &calls]() {
        calls++;
        from_callback = manager.StartTimer(1ms, []() { return std::nullopt; });
        return 10ms;
    });
    REQUIRE(timer);

    WHEN("the callback runs")
    {
        AdvanceTime(10ms);
        auto expire_time = manager.Expire();

        THEN("the new timer is not started, but the periodic timer continues")
        {
            REQUIRE(calls == 1);
            REQUIRE(from_callback == nullptr);
            REQUIRE(expire_time == 10ms);

            AdvanceTime(10ms);
            manager.Expire();
            REQUIRE(calls == 2);
        }
    }
}

TEST_CASE_FIXTURE(ThreadTimerFixture,
                  "a timer started in OnActivation sets the next wakeup of the thread")
{
    DoRunLoop();

    REQUIRE(NextWakeupTime() == 1s);
}

TEST_CASE_FIXTURE(ThreadTimerFixture, "an expired timer is seen as expired in OnActivation")
{
    DoRunLoop();
    REQUIRE(thread.timer_seen_expired == false);

    WHEN("the timer expires")
    {
        AdvanceTimeAndRunLoop(1s);

        THEN("OnActivation sees it as expired in the same wakeup")
        {
            REQUIRE(thread.timer_seen_expired);
        }
    }
}

TEST_SUITE_END();
