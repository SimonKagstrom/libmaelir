#include "application_state.hh"
#include "fnv1a_hash.hh"
#include "mock_debug_assert.hh"
#include "semaphore.hh"
#include "test.hh"

#include <thread>

namespace
{

template <typename T>
concept CanGet = requires(ApplicationState& state) { state.Get<T>(); };

template <typename T>
concept CanSet = requires(ApplicationState& state, AS::storage::value_type_of<T>& value) {
    state.Set<T>(value);
};

template <typename T>
concept CanSnapshot = requires(ApplicationState& state) { state.CheckoutPartialSnapshot<T>(); };

template <typename T>
concept CanQueueWrites = requires(ApplicationState& state) { state.CheckoutQueuedWriter<T>(); };

template <typename T>
concept CanCache = requires { typename ApplicationState::PartialReadOnlyCache<T>; };

template <typename T>
concept CanReset = requires(ApplicationState& state) { state.Reset<T>(); };

template <typename T>
concept CanLock = requires(ApplicationState& state) {
    state.LockWritable<T>();
    state.LockReadable<T>();
};

template <typename T>
concept CanDereferenceTemporary = requires(T (&lock)()) { *lock(); };

template <typename T>
concept HasNameHash = requires { T::kNameHash; };

template <typename T, typename... P>
consteval bool
Contains(AS::parameter_list<P...>)
{
    return (std::is_same_v<T, P> || ...);
}

class CountingNotifier : public IEventNotifier
{
public:
    unsigned count {0};

private:
    void Notify() final
    {
        count++;
    }

    bool NotifyFromIsr() final
    {
        Notify();
        return false;
    }
};

} // namespace

TEST_SUITE_BEGIN("application_state");

TEST_CASE("The application state has default values")
{
    ApplicationState app_state;

    REQUIRE(app_state.Get<AS::wifi::connected>() == false);
    REQUIRE(app_state.Get<AS::test_speed>() == 0);
    REQUIRE(*app_state.Get<AS::test_street>() == "");

    auto p = app_state.Get<AS::gps::position>();
    REQUIRE(p->position == GpsPosition {0.0f, 0.0f});
    REQUIRE(p->speed == 0.0f);
    REQUIRE(p->heading == 0.0f);
}

TEST_CASE("Writes are seen immediately in read-only checkouts")
{
    ApplicationState app_state;
    REQUIRE(app_state.Get<AS::test_speed>() == 0);
    REQUIRE(app_state.Get<AS::test_speed>() == 0);

    app_state.Set<AS::test_speed>(10);
    REQUIRE(app_state.Get<AS::test_speed>() == 10);
    REQUIRE(app_state.Get<AS::test_speed>() == 10);
}

TEST_CASE("Non-atomic members are kept alive via shared pointers")
{
    ApplicationState app_state;
    app_state.Set<AS::test_street>("St Mickelsgatan");
    auto s = app_state.Get<AS::test_street>();
    auto s2 = app_state.Get<AS::test_street>();
    REQUIRE(*s == "St Mickelsgatan");
    REQUIRE(*s2 == "St Mickelsgatan");
    REQUIRE(s.get() == s2.get()); // Same pointer
    app_state.Set<AS::test_street>("Östra Prinsgatan");
    auto s3 = app_state.Get<AS::test_street>();
    REQUIRE(*s == "St Mickelsgatan");
    REQUIRE(*s2 == "St Mickelsgatan");
    REQUIRE(*s3 == "Östra Prinsgatan");

    s = app_state.Get<AS::test_street>();
    REQUIRE(*s == "Östra Prinsgatan");
}

TEST_CASE("Non-atomic structs can be written via value")
{
    ApplicationState app_state;
    GpsData gps_data {
        .position = {59.3293f, 18.0686f},
        .speed = 50.0f,
        .heading = 90.0f,
    };

    app_state.Set<AS::gps::position>(gps_data);
    auto p = app_state.Get<AS::gps::position>();

    REQUIRE(p->position == GpsPosition {59.3293f, 18.0686f});
    REQUIRE(p->speed == 50.0f);
    REQUIRE(p->heading == 90.0f);
}

TEST_CASE("Partial snapshot and state cache sizes are reasonable")
{
    // A reference to the application state, and the rest (with the changed bits) in 8 bytes
    constexpr auto kSmallSize = sizeof(void*) + 8;

    ApplicationState app_state;

    WHEN("a partial snapshot is used")
    {
        // 5 bytes of values
        auto small = app_state.CheckoutPartialSnapshot<AS::test_millivolts,
                                                       AS::test_speed,
                                                       AS::test_temperature,
                                                       AS::test_flag>();
        auto big = app_state.CheckoutPartialSnapshot<AS::test_millivolts,
                                                     AS::test_speed,
                                                     AS::test_temperature,
                                                     AS::test_flag,
                                                     AS::test_street>();

        THEN("it's small for small values")
        {
            CHECK(sizeof(small) <= kSmallSize);
            CHECK(sizeof(small) < sizeof(big));
        }
    }

    WHEN("a partial state cache is used")
    {
        // 3 bytes of values, both the current and previous
        using Small = ApplicationState::
            PartialReadOnlyCache<AS::test_speed, AS::test_temperature, AS::test_flag>;
        using Big = ApplicationState::PartialReadOnlyCache<AS::test_speed,
                                                           AS::test_temperature,
                                                           AS::test_flag,
                                                           AS::test_street>;

        THEN("it's small for small values")
        {
            CHECK(sizeof(Small) <= kSmallSize);
            CHECK(sizeof(Small) < sizeof(Big));
        }
    }
}

TEST_CASE("A partial snapshot keeps a cached state")
{
    ApplicationState app_state;
    auto snapshot = app_state.CheckoutPartialSnapshot<AS::test_speed, AS::test_millivolts>();

    REQUIRE(snapshot.Get<AS::test_speed>() == 0);

    // In the snapshot
    app_state.Set<AS::test_speed>(10);
    // Not in the snapshot
    app_state.Set<AS::test_temperature>(45);

    REQUIRE(app_state.Get<AS::test_speed>() == 10);
    // Uses the cached copy
    REQUIRE(snapshot.Get<AS::test_speed>() == 0);
    REQUIRE(app_state.Get<AS::test_temperature>() == 45);

    snapshot.Set<AS::test_speed>(20);
    REQUIRE(app_state.Get<AS::test_speed>() == 10);
    REQUIRE(snapshot.Get<AS::test_speed>() == 20);
}


TEST_CASE("Writes in partial snapshots are written back on destruction")
{
    ApplicationState app_state;
    app_state.Set<AS::test_street>("Tunavägen");

    {
        auto snapshot = app_state.CheckoutPartialSnapshot<AS::test_speed, AS::test_street>();

        snapshot.Set<AS::test_speed>(10);
        snapshot.Set<AS::test_street>("St Mickelsgatan");

        REQUIRE(snapshot.Get<AS::test_speed>() == 10);
        REQUIRE(snapshot.Get<AS::test_street>() == "St Mickelsgatan");

        REQUIRE(app_state.Get<AS::test_speed>() == 0);
        REQUIRE(*app_state.Get<AS::test_street>() == "Tunavägen");
    }

    REQUIRE(app_state.Get<AS::test_speed>() == 10);
    REQUIRE(*app_state.Get<AS::test_street>() == "St Mickelsgatan");
}


TEST_CASE("PartialStateCaches can be used to track changes")
{
    ApplicationState app_state;
    auto state_cache =
        ApplicationState::PartialReadOnlyCache<AS::test_speed, AS::test_millivolts, AS::test_street>(
            app_state);

    WHEN("a value in the global application state is changed")
    {
        app_state.Set<AS::test_speed>(10);

        THEN("it's not visible until Pull is called on the partial state cache")
        {
            const auto& co = state_cache.Pull();
            REQUIRE(co.Get<AS::test_speed>() == 10);
        }

        AND_THEN("it's marked as being changed")
        {
            const auto& co = state_cache.Pull();
            REQUIRE(co.Get<AS::test_speed>() == 10);
            REQUIRE(co.IsChanged<AS::test_speed>() == true);

            THEN("other parameters are not marked as changed")
            {
                REQUIRE(co.IsChanged<AS::test_millivolts>() == false);
            }

            AND_WHEN("it's pulled again")
            {
                const auto& next_co = state_cache.Pull();
                THEN("the change is unmarked again")
                {
                    REQUIRE(next_co.IsChanged<AS::test_speed>() == false);
                }
                AND_THEN("the value is still correct")
                {
                    REQUIRE(next_co.Get<AS::test_speed>() == 10);
                }
            }
        }

        AND_WHEN("another change is made")
        {
            app_state.Set<AS::test_speed>(11);
            const auto& co = state_cache.Pull();
            THEN("also that is visible after pulling")
            {
                REQUIRE(co.Get<AS::test_speed>() == 11);
            }
            AND_THEN("the change is marked")
            {
                REQUIRE(co.IsChanged<AS::test_speed>() == true);
                REQUIRE(co.IsChanged<AS::test_millivolts>() == false);
            }
        }
    }

    WHEN("the user wants to use change callbacks")
    {
        uint8_t cb_speed = 124;
        uint16_t cb_millivolts = 124;
        std::string cb_street = "Kalle Anka";

        auto old_cb_speed = app_state.Get<AS::test_speed>();
        auto old_cb_millivolts = app_state.Get<AS::test_millivolts>();
        auto old_cb_street = *app_state.Get<AS::test_street>();

        app_state.Set<AS::test_speed>(10);
        app_state.Set<AS::test_street>("St Mickelsgatan");

        const auto& co = state_cache.Pull();

        THEN("a callback can be invoked for each change")
        {
            co.OnChanged<AS::test_speed>([&]() { cb_speed = co.Get<AS::test_speed>(); })
                .OnChanged<AS::test_millivolts>(
                    [&]() { cb_millivolts = co.Get<AS::test_millivolts>(); })
                .OnChanged<AS::test_street>([&]() { cb_street = co.Get<AS::test_street>(); });

            REQUIRE(cb_speed == 10);
            REQUIRE(cb_millivolts == 124);
            REQUIRE(cb_street == "St Mickelsgatan");
        }
        AND_THEN("a callback with the new value can be invoked for each change")
        {
            co.OnNewValue<AS::test_speed>([&](const auto& new_value) { cb_speed = new_value; })
                .OnNewValue<AS::test_millivolts>(
                    [&](const auto& new_value) { cb_millivolts = new_value; })
                .OnNewValue<AS::test_street>([&](const auto& new_value) { cb_street = new_value; });

            REQUIRE(cb_speed == 10);
            REQUIRE(cb_millivolts == 124);
            REQUIRE(cb_street == "St Mickelsgatan");
        }
        AND_THEN("a callback with the both the old and new value can be invoked for each change")
        {
            co.OnChangedValue<AS::test_speed>([&](const auto& old, const auto& new_value) {
                  old_cb_speed = old;
                  cb_speed = new_value;
              })
                .OnChangedValue<AS::test_millivolts>([&](const auto& old, const auto& new_value) {
                    old_cb_millivolts = old;
                    cb_millivolts = new_value;
                })
                .OnChangedValue<AS::test_street>([&](const auto& old, const auto& new_value) {
                    old_cb_street = old;
                    cb_street = new_value;
                });


            REQUIRE(old_cb_speed == 0);
            REQUIRE(cb_speed == 10);

            REQUIRE(old_cb_millivolts == 0);
            REQUIRE(cb_millivolts == 124);

            REQUIRE(old_cb_street == "");
            REQUIRE(cb_street == "St Mickelsgatan");
        }

        AND_THEN("the change callback functions can be freely mixed")
        {
            co.OnChangedValue<AS::test_speed>([&](const auto& old, const auto& new_value) {
                  old_cb_speed = old;
                  cb_speed = new_value;
              })
                .OnChanged<AS::test_millivolts>(
                    [&]() { cb_millivolts = co.Get<AS::test_millivolts>(); })
                .OnNewValue<AS::test_street>([&](const auto& new_value) { cb_street = new_value; });


            REQUIRE(old_cb_speed == 0);
            REQUIRE(cb_speed == 10);

            REQUIRE(cb_millivolts == 124);
            REQUIRE(cb_street == "St Mickelsgatan");
        }
    }
}

TEST_CASE("A pulled partial state cache keeps its values until pulled again")
{
    ApplicationState app_state;
    auto state_cache =
        ApplicationState::PartialReadOnlyCache<AS::test_speed, AS::test_street>(app_state);

    app_state.Set<AS::test_speed>(10);
    app_state.Set<AS::test_street>("Tunavägen");
    const auto& co = state_cache.Pull();
    REQUIRE(co.Get<AS::test_street>() == "Tunavägen");

    WHEN("the global values are changed after pulling")
    {
        app_state.Set<AS::test_speed>(11);
        app_state.Set<AS::test_street>("St Mickelsgatan");

        THEN("the checkout still holds the pulled values")
        {
            REQUIRE(co.Get<AS::test_speed>() == 10);
            REQUIRE(co.Get<AS::test_street>() == "Tunavägen");
            REQUIRE(state_cache.Get<AS::test_speed>() == 10);
            REQUIRE(state_cache.Get<AS::test_street>() == "Tunavägen");
        }

        AND_WHEN("the cache is pulled again")
        {
            const auto& next_co = state_cache.Pull();

            THEN("the new values are visible, and marked as changed")
            {
                REQUIRE(next_co.Get<AS::test_speed>() == 11);
                REQUIRE(next_co.Get<AS::test_street>() == "St Mickelsgatan");
                REQUIRE(next_co.IsChanged<AS::test_speed>());
                REQUIRE(next_co.IsChanged<AS::test_street>());
            }

            AND_WHEN("the values are changed and pulled a third time")
            {
                app_state.Set<AS::test_speed>(12);
                app_state.Set<AS::test_street>("Östra Prinsgatan");

                REQUIRE(next_co.Get<AS::test_speed>() == 11);
                REQUIRE(next_co.Get<AS::test_street>() == "St Mickelsgatan");

                const auto& third_co = state_cache.Pull();

                THEN("the reused buffer holds the new values, and the old ones are the previous")
                {
                    REQUIRE(third_co.Get<AS::test_speed>() == 12);
                    REQUIRE(third_co.Get<AS::test_street>() == "Östra Prinsgatan");

                    third_co
                        .OnChangedValue<AS::test_speed>([](const auto& old, const auto& new_value) {
                            REQUIRE(old == 11);
                            REQUIRE(new_value == 12);
                        })
                        .OnChangedValue<AS::test_street>(
                            [](const auto& old, const auto& new_value) {
                                REQUIRE(old == "St Mickelsgatan");
                                REQUIRE(new_value == "Östra Prinsgatan");
                            });
                }
            }
        }
    }
}

TEST_CASE("Partial state caches share non-atomic values with the global state")
{
    ApplicationState app_state;
    app_state.Set<AS::test_street>("Tunavägen");

    auto state_cache =
        ApplicationState::PartialReadOnlyCache<AS::test_speed, AS::test_street>(app_state);

    WHEN("a non-atomic value is unchanged between pulls")
    {
        const auto* before = &state_cache.Get<AS::test_street>();

        app_state.Set<AS::test_speed>(10);
        const auto& co = state_cache.Pull();

        THEN("the value is not copied")
        {
            REQUIRE(co.IsChanged<AS::test_speed>());
            REQUIRE(co.IsChanged<AS::test_street>() == false);
            REQUIRE(&co.Get<AS::test_street>() == before);
            REQUIRE(&co.Get<AS::test_street>() == app_state.Get<AS::test_street>().get());
        }
    }

    WHEN("a non-atomic value is changed and then changed back between pulls")
    {
        const auto* before = &state_cache.Get<AS::test_street>();

        app_state.Set<AS::test_street>("St Mickelsgatan");
        app_state.Set<AS::test_street>("Tunavägen");
        const auto& co = state_cache.Pull();

        THEN("the new value is pulled, but not marked as changed")
        {
            REQUIRE(&co.Get<AS::test_street>() != before);
            REQUIRE(&co.Get<AS::test_street>() == app_state.Get<AS::test_street>().get());
            REQUIRE(co.Get<AS::test_street>() == "Tunavägen");
            REQUIRE(co.IsChanged<AS::test_street>() == false);
        }
    }

    WHEN("a reference to a non-atomic value is taken, and the global value changes")
    {
        app_state.Set<AS::test_street>("St Mickelsgatan");
        const auto& old_value = state_cache.Get<AS::test_street>();

        THEN("the reference is unaffected before pulling")
        {
            REQUIRE(old_value == "Tunavägen");
        }

        AND_WHEN("the cache is pulled")
        {
            const auto& co = state_cache.Pull();

            THEN("the new value is passed by reference")
            {
                REQUIRE(co.IsChanged<AS::test_street>());

                co.OnNewValue<AS::test_street>([&app_state](const auto& value) {
                    REQUIRE(&value == app_state.Get<AS::test_street>().get());
                    REQUIRE(value == "St Mickelsgatan");
                });
            }

            AND_THEN("the reference is still valid, and holds the previous value")
            {
                REQUIRE(old_value == "Tunavägen");

                co.OnChangedValue<AS::test_street>(
                    [&old_value](const auto& previous, const auto& value) {
                        REQUIRE(&previous == &old_value);
                        REQUIRE(value == "St Mickelsgatan");
                    });
            }
        }
    }
}

TEST_CASE("A single-parameter partial state cache tracks non-atomic values")
{
    ApplicationState app_state;
    auto state_cache = ApplicationState::PartialReadOnlyCache<AS::gps::position>(app_state);

    REQUIRE(state_cache.Get<AS::gps::position>().speed == 0.0f);

    app_state.Set<AS::gps::position>(GpsData {.position = {59.3293f, 18.0686f}, .speed = 50.0f});
    REQUIRE(state_cache.Get<AS::gps::position>().speed == 0.0f);

    const auto& co = state_cache.Pull();
    REQUIRE(co.IsChanged<AS::gps::position>());
    REQUIRE(co.Get<AS::gps::position>().speed == 50.0f);
    REQUIRE(&co.Get<AS::gps::position>() == app_state.Get<AS::gps::position>().get());

    REQUIRE(state_cache.Pull().IsChanged<AS::gps::position>() == false);
}

TEST_CASE("Listeners can be added to the application state")
{
    ApplicationState app_state;
    os::binary_semaphore sem {0}, sem_other {0};

    auto listener = app_state.AttachListener<AS::test_speed, AS::test_street>(sem);
    auto listener_2 = app_state.AttachListener<AS::test_street>(sem_other);
    WHEN("a non-listened to parameter is changed")
    {
        app_state.Set<AS::test_temperature>(45);

        THEN("the listeners are not notified")
        {
            REQUIRE(sem.try_acquire() == false);
            REQUIRE(sem_other.try_acquire() == false);
        }
    }
    AND_THEN("listened to parameters are notified")
    {
        // Not listened to by the second listener
        app_state.Set<AS::test_speed>(10);
        REQUIRE(sem.try_acquire() == true);
        REQUIRE(sem_other.try_acquire() == false);

        // Listened to by both
        app_state.Set<AS::test_street>("St Mickelsgatan");
        REQUIRE(sem.try_acquire() == true);
        REQUIRE(sem_other.try_acquire() == true);
        REQUIRE(sem.try_acquire() == false); // No extra notifications

        AND_WHEN("the same value is set")
        {
            app_state.Set<AS::test_speed>(10);
            app_state.Set<AS::test_street>("St Mickelsgatan");
            THEN("there is no notification")
            {
                REQUIRE(sem.try_acquire() == false);
                REQUIRE(sem_other.try_acquire() == false);
            }
        }
        AND_WHEN("the listener is removed")
        {
            listener.Reset();
            app_state.Set<AS::test_street>("Östra Hamngatan");

            THEN("notifications are no longer sent")
            {
                REQUIRE(sem.try_acquire() == false);
            }
            AND_THEN("other listeners are still notified")
            {
                REQUIRE(sem_other.try_acquire() == true);
            }
        }
    }
}


TEST_CASE("A new listener isn't notified of what a removed listener listened to")
{
    ApplicationState app_state;
    os::binary_semaphore sem_removed {0}, sem_new {0};

    auto removed = app_state.AttachListener<AS::test_speed, AS::test_street>(sem_removed);
    removed.Reset();

    // Takes the place of the removed listener
    auto listener = app_state.AttachListener<AS::test_street>(sem_new);

    WHEN("a parameter only the removed listener listened to is changed")
    {
        app_state.Set<AS::test_speed>(10);

        THEN("no-one is notified")
        {
            REQUIRE(sem_new.try_acquire() == false);
            REQUIRE(sem_removed.try_acquire() == false);
        }
    }

    WHEN("a parameter both listened to is changed")
    {
        app_state.Set<AS::test_street>("Kungsgatan");

        THEN("only the new listener is notified")
        {
            REQUIRE(sem_new.try_acquire() == true);
            REQUIRE(sem_removed.try_acquire() == false);
        }
    }
}


TEST_CASE("There's a finite number of listeners that can be attached")
{
    ApplicationState app_state;
    os::binary_semaphore sem {0};

    WHEN("the maximum number of listeners is reached")
    {
        std::vector<ListenerCookie> listeners;
        std::vector<std::unique_ptr<os::binary_semaphore>> semaphores;
        for (size_t i = 0; i < kMaxApplicationStateListeners; ++i)
        {
            semaphores.push_back(std::make_unique<os::binary_semaphore>(0));
            auto cur = app_state.AttachListener<AS::test_speed>(*semaphores[i]);
            REQUIRE(cur);
            listeners.push_back(std::move(cur));
        }

        THEN("all can be notified with set")
        {
            app_state.Set<AS::test_speed>(99);
            for (auto& sem : semaphores)
            {
                CHECK(sem->try_acquire() == true);
            }
        }
        AND_THEN("all can be notified with a queued writer")
        {
            {
                auto queued_writer = app_state.CheckoutQueuedWriter<AS::test_speed>();
                queued_writer.Set<AS::test_speed>(99);
            }
            for (auto& sem : semaphores)
            {
                CHECK(sem->try_acquire() == true);
            }
        }

        THEN("no more listeners can be added")
        {
            MockAssertHandler asserts;
            auto r_asserts = NAMED_REQUIRE_CALL(asserts, OnAssert(_, _, _));

            auto extra_listener = app_state.AttachListener<AS::test_speed>(sem);
            REQUIRE(!extra_listener);

            THEN("the debug assert is triggered")
            {
                r_asserts = nullptr;
            }

            AND_WHEN("a listener is removed")
            {
                listeners[0].Reset();

                THEN("a new listener can be added")
                {
                    auto new_listener = app_state.AttachListener<AS::test_speed>(sem);
                    REQUIRE(new_listener);
                }
            }
        }
    }
}


TEST_CASE("Snapshots affect listeners on destruction")
{
    ApplicationState app_state;
    os::binary_semaphore sem {0}, sem_other {0};

    auto listener = app_state.AttachListener<AS::test_speed, AS::test_temperature>(sem);
    auto listener_other = app_state.AttachListener<AS::test_millivolts>(sem_other);

    {
        auto snapshot = app_state.CheckoutPartialSnapshot<AS::test_speed>();
        snapshot.Set<AS::test_speed>(10);
        REQUIRE(sem.try_acquire() == false);
        snapshot.Set<AS::test_speed>(11);
        REQUIRE(sem.try_acquire() == false);
        REQUIRE(app_state.Get<AS::test_speed>() == 0);

        REQUIRE(sem_other.try_acquire() == false);
    }

    REQUIRE(app_state.Get<AS::test_speed>() == 11);
    REQUIRE(sem.try_acquire() == true);
}

TEST_CASE("structs can be changed in parts in partial snapshots")
{
    ApplicationState app_state;
    os::binary_semaphore sem {0};

    auto listener = app_state.AttachListener<AS::gps::position>(sem);

    WHEN("a reference is gotten, and a change is made")
    {
        {
            auto snapshot = app_state.CheckoutPartialSnapshot<AS::gps::position>();

            auto& p = snapshot.GetWritableReference<AS::gps::position>();

            REQUIRE(p.speed == 0.0f);
            p.speed = 50.0f;
        }

        THEN("the value is written back, and listeners notified")
        {
            REQUIRE(app_state.Get<AS::gps::position>()->speed == 50.0f);
            REQUIRE(sem.try_acquire() == true);
        }
    }

    WHEN("a reference is gotten, without changes")
    {
        {
            auto snapshot = app_state.CheckoutPartialSnapshot<AS::gps::position>();

            auto& p = snapshot.GetWritableReference<AS::gps::position>();

            REQUIRE(p.speed == 0.0f);
        }

        THEN("nothing is written, and no-one is notified")
        {
            REQUIRE(app_state.Get<AS::gps::position>()->speed == 0.0f);
            REQUIRE(sem.try_acquire() == false);
        }
    }
}

TEST_CASE("a queued writer only writes what it has to")
{
    ApplicationState app_state;

    WHEN("no values are written")
    {
        {
            auto qw = app_state.CheckoutQueuedWriter<AS::test_speed, AS::test_millivolts>();
        }

        THEN("nothing changes globally")
        {
            REQUIRE(app_state.Get<AS::test_speed>() == 0);
            REQUIRE(app_state.Get<AS::test_millivolts>() == 0);
        }
    }

    WHEN("a single value is written")
    {
        {
            auto qw = app_state.CheckoutQueuedWriter<AS::test_speed, AS::test_millivolts>();
            qw.Set<AS::test_millivolts>(10);
        }

        THEN("only the written value changes globally")
        {
            REQUIRE(app_state.Get<AS::test_speed>() == 0);
            REQUIRE(app_state.Get<AS::test_millivolts>() == 10);
        }
    }
}

TEST_CASE("listeners are notified of multiple changes in a batch")
{
    ApplicationState app_state;
    os::binary_semaphore sem {0};

    auto listener = app_state.AttachListener<AS::test_speed, AS::test_millivolts>(sem);

    {
        auto qw = app_state.CheckoutQueuedWriter<AS::test_speed, AS::test_millivolts>();

        qw.Set<AS::test_speed>(10);
        qw.Set<AS::test_millivolts>(3000);

        THEN("the writes are not yet visible")
        {
            REQUIRE(app_state.Get<AS::test_speed>() == 0);
            REQUIRE(app_state.Get<AS::test_millivolts>() == 0);

            REQUIRE(sem.try_acquire() == false);
        }
    }

    THEN("the writes are done, and the listener notified once")
    {
        REQUIRE(app_state.Get<AS::test_speed>() == 10);
        REQUIRE(app_state.Get<AS::test_millivolts>() == 3000);

        // This test will actually always succeed in unittests, as the code executes sequentially
        REQUIRE(sem.try_acquire() == true);
        REQUIRE(sem.try_acquire() == false);
    }
}

TEST_CASE("Non-atomic values are not copied needlessly when written")
{
    ApplicationState app_state;
    os::binary_semaphore sem {0};
    auto listener = app_state.AttachListener<AS::test_copy_counted>(sem);

    CopyCounted::copies = 0;

    WHEN("an equal value is set")
    {
        app_state.Set<AS::test_copy_counted>(CopyCounted {});

        THEN("it's compared without copies, and not written")
        {
            REQUIRE(CopyCounted::copies == 0);
            REQUIRE(sem.try_acquire() == false);
        }
    }

    WHEN("a new temporary value is set")
    {
        app_state.Set<AS::test_copy_counted>(CopyCounted {1});

        THEN("it's moved into the global state")
        {
            REQUIRE(CopyCounted::copies == 0);
            REQUIRE(app_state.Get<AS::test_copy_counted>()->value == 1);
            REQUIRE(sem.try_acquire());
        }
    }

    WHEN("a new value is set from a variable")
    {
        const CopyCounted value {2};
        app_state.Set<AS::test_copy_counted>(value);

        THEN("it's copied once, into the global state")
        {
            REQUIRE(CopyCounted::copies == 1);
            REQUIRE(app_state.Get<AS::test_copy_counted>()->value == 2);
            REQUIRE(sem.try_acquire());
        }
    }

    WHEN("a value is changed in a partial snapshot")
    {
        {
            auto snapshot = app_state.CheckoutPartialSnapshot<AS::test_copy_counted>();
            snapshot.GetWritableReference<AS::test_copy_counted>().value = 3;
        }

        THEN("only the checkout copies, and the value is moved back")
        {
            REQUIRE(CopyCounted::copies == 1);
            REQUIRE(app_state.Get<AS::test_copy_counted>()->value == 3);
            REQUIRE(sem.try_acquire());
        }
    }

    WHEN("a reference is taken in a partial snapshot, without changes")
    {
        {
            auto snapshot = app_state.CheckoutPartialSnapshot<AS::test_copy_counted>();
            snapshot.GetWritableReference<AS::test_copy_counted>();
        }

        THEN("only the checkout copies, and nothing is written")
        {
            REQUIRE(CopyCounted::copies == 1);
            REQUIRE(sem.try_acquire() == false);
        }
    }

    WHEN("a temporary value is set in a queued writer")
    {
        app_state.CheckoutQueuedWriter<AS::test_copy_counted>().Set<AS::test_copy_counted>(
            CopyCounted {4});

        THEN("it's moved all the way into the global state")
        {
            REQUIRE(CopyCounted::copies == 0);
            REQUIRE(app_state.Get<AS::test_copy_counted>()->value == 4);
            REQUIRE(sem.try_acquire());
        }
    }
}

TEST_CASE("Written values are converted to the type of the parameter")
{
    ApplicationState app_state;
    os::binary_semaphore sem {0};
    auto listener = app_state.AttachListener<AS::test_millivolts, AS::gps::position>(sem);

    app_state.Set<AS::test_millivolts>(48300);
    REQUIRE(sem.try_acquire());

    WHEN("a value of another type is set, which converts to the current value")
    {
        // E.g., the result of a float calculation
        const float millivolts = 48300.25f;
        app_state.Set<AS::test_millivolts>(millivolts);

        THEN("it's compared after the conversion, so nothing changes")
        {
            REQUIRE(app_state.Get<AS::test_millivolts>() == 48300);
            REQUIRE(sem.try_acquire() == false);
        }
    }

    WHEN("structs are set from braced initializers")
    {
        app_state.Set<AS::gps::position>({.position = {59.3293f, 18.0686f}, .speed = 50.0f});

        THEN("the value is written")
        {
            REQUIRE(app_state.Get<AS::gps::position>()->speed == 50.0f);
            REQUIRE(sem.try_acquire());
        }

        AND_WHEN("written via a queued writer and a partial snapshot")
        {
            app_state.CheckoutQueuedWriter<AS::gps::position>().Set<AS::gps::position>(
                {.speed = 25.0f});
            REQUIRE(app_state.Get<AS::gps::position>()->speed == 25.0f);

            app_state.CheckoutPartialSnapshot<AS::gps::position>().Set<AS::gps::position>(
                {.speed = 15.0f});
            REQUIRE(app_state.Get<AS::gps::position>()->speed == 15.0f);
        }
    }
}

TEST_CASE("Grouped parameters are independent of each other")
{
    ApplicationState app_state;

    THEN("they have default values")
    {
        REQUIRE(app_state.Get<AS::test_group::number>() == 17);
        REQUIRE(*app_state.Get<AS::test_group::text>() == "default");
        REQUIRE(app_state.Get<AS::test_group::counted>()->value == 0);
        REQUIRE(app_state.Get<AS::test_group::type>() == true);
        REQUIRE(app_state.Get<AS::test_group::nested::flag>() == true);
    }

    WHEN("a parameter has the same name as one outside the group")
    {
        app_state.Set<AS::test_speed>(10);

        THEN("they are still different parameters")
        {
            REQUIRE(app_state.Get<AS::test_speed>() == 10);
            REQUIRE(app_state.Get<AS::test_group::test_speed>() == 70000);

            AND_THEN("they can be used together")
            {
                {
                    auto ps =
                        app_state
                            .CheckoutPartialSnapshot<AS::test_speed, AS::test_group::test_speed>();
                    REQUIRE(ps.Get<AS::test_speed>() == 10);
                    REQUIRE(ps.Get<AS::test_group::test_speed>() == 70000);

                    ps.Set<AS::test_speed>(20);
                    ps.Set<AS::test_group::test_speed>(80000);
                }
                REQUIRE(app_state.Get<AS::test_speed>() == 20);
                REQUIRE(app_state.Get<AS::test_group::test_speed>() == 80000);
            }
        }
    }

    WHEN("a parameter is written while another is changed in a snapshot")
    {
        {
            auto ps = app_state.CheckoutPartialSnapshot<AS::test_group::text>();
            ps.GetWritableReference<AS::test_group::text>() += " changed";

            // E.g., by another thread
            app_state.Set<AS::test_group::number>(18);
        }

        THEN("none of the changes are lost")
        {
            REQUIRE(*app_state.Get<AS::test_group::text>() == "default changed");
            REQUIRE(app_state.Get<AS::test_group::number>() == 18);
        }
    }

    WHEN("a parameter is changed")
    {
        os::binary_semaphore sem_number {0}, sem_flag {0};
        auto number_listener = app_state.AttachListener<AS::test_group::number>(sem_number);
        auto flag_listener = app_state.AttachListener<AS::test_group::nested::flag>(sem_flag);

        app_state.Set<AS::test_group::number>(18);

        THEN("only its listeners are notified")
        {
            REQUIRE(sem_number.try_acquire() == true);
            REQUIRE(sem_flag.try_acquire() == false);
        }
    }
}

TEST_CASE("Groups can be used as lists of parameters")
{
    ApplicationState app_state;

    // Without the parameter which isn't in the application state
    static_assert(std::is_same_v<AS::test_group::parameters,
                                 AS::parameter_list<AS::test_group::number,
                                                    AS::test_group::text,
                                                    AS::test_group::counted,
                                                    AS::test_group::test_speed,
                                                    AS::test_group::type,
                                                    AS::test_group::nested::flag,
                                                    AS::test_group::server::url,
                                                    AS::test_group::server::id>>);

    WHEN("a listener is attached to a group (and a parameter)")
    {
        os::binary_semaphore sem {0};
        auto listener = app_state.AttachListener<AS::test_group, AS::test_flag>(sem);

        THEN("it's notified of changes to all in the group")
        {
            app_state.Set<AS::test_group::number>(18);
            REQUIRE(sem.try_acquire() == true);
            app_state.Set<AS::test_group::text>("other");
            REQUIRE(sem.try_acquire() == true);
            app_state.Set<AS::test_group::nested::flag>(false);
            REQUIRE(sem.try_acquire() == true);
        }
        AND_THEN("it's notified of the other parameter")
        {
            app_state.Set<AS::test_flag>(true);
            REQUIRE(sem.try_acquire() == true);
        }
        AND_THEN("it's not notified of parameters outside the group")
        {
            app_state.Set<AS::test_speed>(10);
            REQUIRE(sem.try_acquire() == false);
        }
        AND_WHEN("the listener is removed")
        {
            listener.Reset();
            app_state.Set<AS::test_group::number>(18);
            app_state.Set<AS::test_group::nested::flag>(false);

            THEN("it's no longer notified")
            {
                REQUIRE(sem.try_acquire() == false);
            }
        }
    }

    WHEN("a listener is attached to a nested group")
    {
        os::binary_semaphore sem {0};
        auto listener = app_state.AttachListener<AS::test_group::nested>(sem);

        THEN("it's only notified of changes to the nested group")
        {
            app_state.Set<AS::test_group::number>(18);
            REQUIRE(sem.try_acquire() == false);
            app_state.Set<AS::test_group::nested::flag>(false);
            REQUIRE(sem.try_acquire() == true);
        }
    }

    WHEN("a group is used in a read-only cache")
    {
        auto state_cache =
            ApplicationState::PartialReadOnlyCache<AS::test_speed, AS::test_group>(app_state);

        app_state.Set<AS::test_group::text>("other");
        app_state.Set<AS::test_group::nested::flag>(false);
        const auto& co = state_cache.Pull();

        THEN("changes are seen per parameter")
        {
            REQUIRE(co.IsChanged<AS::test_group::text>());
            REQUIRE(co.IsChanged<AS::test_group::nested::flag>());
            REQUIRE_FALSE(co.IsChanged<AS::test_group::number>());
            REQUIRE_FALSE(co.IsChanged<AS::test_group::test_speed>());
            REQUIRE_FALSE(co.IsChanged<AS::test_speed>());

            REQUIRE(co.Get<AS::test_group::text>() == "other");
            REQUIRE(co.Get<AS::test_group::number>() == 17);
        }
    }

    WHEN("a group is written in a batch")
    {
        os::binary_semaphore sem {0};
        auto listener = app_state.AttachListener<AS::test_group>(sem);

        auto require_only_changed_written = [&app_state, &sem]() {
            REQUIRE(app_state.Get<AS::test_group::number>() == 18);
            REQUIRE(app_state.Get<AS::test_group::nested::flag>() == false);
            REQUIRE(*app_state.Get<AS::test_group::text>() == "other");
            REQUIRE(app_state.Get<AS::test_group::test_speed>() == 70000);
            REQUIRE(sem.try_acquire() == true);
        };

        THEN("a partial snapshot only writes the changed parameters")
        {
            {
                auto ps = app_state.CheckoutPartialSnapshot<AS::test_group>();

                ps.Set<AS::test_group::number>(ps.Get<AS::test_group::number>() + 1);
                ps.Set<AS::test_group::nested::flag>(false);

                // E.g., by another thread
                app_state.Set<AS::test_group::text>("other");
                REQUIRE(sem.try_acquire() == true);
            }
            require_only_changed_written();
        }
        AND_THEN("a queued writer only writes the changed parameters")
        {
            {
                auto qw = app_state.CheckoutQueuedWriter<AS::test_group>();

                qw.Set<AS::test_group::number>(18);
                qw.Set<AS::test_group::nested::flag>(false);

                // E.g., by another thread
                app_state.Set<AS::test_group::text>("other");
                REQUIRE(sem.try_acquire() == true);
            }
            require_only_changed_written();
        }
    }
}

TEST_CASE("Parameters and groups can be reset to their default values")
{
    ApplicationState app_state;
    os::binary_semaphore sem {0}, sem_other {0};

    app_state.Set<AS::test_speed>(10);
    app_state.Set<AS::test_group::number>(18);
    app_state.Set<AS::test_group::text>("other");
    app_state.Set<AS::test_group::nested::flag>(false);
    app_state.Set<AS::test_group::server::url>("https://example.com");

    auto listener = app_state.AttachListener<AS::test_speed, AS::test_group>(sem);
    auto listener_other = app_state.AttachListener<AS::test_group::server>(sem_other);

    WHEN("a group and a parameter are reset")
    {
        app_state.Reset<AS::test_group::nested, AS::test_speed, AS::test_group::number>();

        THEN("they get their default values")
        {
            REQUIRE(app_state.Get<AS::test_speed>() == 0);
            REQUIRE(app_state.Get<AS::test_group::number>() == 17);
            REQUIRE(app_state.Get<AS::test_group::nested::flag>() == true);
        }
        AND_THEN("others keep their values")
        {
            REQUIRE(*app_state.Get<AS::test_group::text>() == "other");
            REQUIRE(*app_state.Get<AS::test_group::server::url>() == "https://example.com");
        }
        AND_THEN("the listeners are notified once")
        {
            REQUIRE(sem.try_acquire() == true);
            REQUIRE(sem.try_acquire() == false);
            REQUIRE(sem_other.try_acquire() == false);
        }
    }

    WHEN("parameters which already have their default values are reset")
    {
        app_state.Reset<AS::test_group::counted, AS::test_group::type>();

        THEN("no-one is notified")
        {
            REQUIRE(sem.try_acquire() == false);
        }
    }

    WHEN("everything in a group is reset")
    {
        app_state.Reset<AS::test_group>();

        THEN("all in the group, also nested, get their default values")
        {
            REQUIRE(app_state.Get<AS::test_group::number>() == 17);
            REQUIRE(*app_state.Get<AS::test_group::text>() == "default");
            REQUIRE(app_state.Get<AS::test_group::nested::flag>() == true);
            REQUIRE(*app_state.Get<AS::test_group::server::url>() == "");
            REQUIRE(app_state.Get<AS::test_speed>() == 10);
        }
    }
}

TEST_CASE("In-place parameters are used without copying them")
{
    ApplicationState app_state;
    CountingNotifier notifier, notifier_group, notifier_other;

    auto listener = app_state.AttachListener<AS::test_in_place>(notifier);
    auto listener_group = app_state.AttachListener<AS::test_in_place_group>(notifier_group);
    auto listener_other = app_state.AttachListener<AS::test_speed>(notifier_other);

    THEN("they have default values")
    {
        REQUIRE(app_state.LockReadable<AS::test_in_place>()->count == 3);
        REQUIRE(app_state.LockReadable<AS::test_in_place_group::data>()->count == 3);
    }

    WHEN("one is written")
    {
        const InPlaceData* written = nullptr;

        {
            auto data = app_state.LockWritable<AS::test_in_place>();

            data->count = 4;
            (*data).buffer[511] = 5;
            written = &*data;

            // Notified when unlocked
            REQUIRE(notifier.count == 0);
        }

        THEN("the same instance is read")
        {
            const auto data = app_state.LockReadable<AS::test_in_place>();

            REQUIRE(&*data == written);
            REQUIRE(data->count == 4);
            REQUIRE(data->buffer[511] == 5);
        }
        AND_THEN("only its listeners are notified, once")
        {
            REQUIRE(notifier.count == 1);
            REQUIRE(notifier_group.count == 0);
            REQUIRE(notifier_other.count == 0);
        }
        AND_THEN("other in-place parameters keep their values")
        {
            REQUIRE(app_state.LockReadable<AS::test_in_place_group::data>()->count == 3);
        }
    }

    WHEN("one in a group is written")
    {
        app_state.LockWritable<AS::test_in_place_group::data>()->count = 4;

        THEN("the listeners of the group are notified")
        {
            REQUIRE(notifier_group.count == 1);
            REQUIRE(notifier.count == 0);
        }
    }

    WHEN("one is read")
    {
        REQUIRE(app_state.LockReadable<AS::test_in_place>()->count == 3);

        THEN("no-one is notified")
        {
            REQUIRE(notifier.count == 0);
        }
    }

    WHEN("one is locked")
    {
        auto data = app_state.LockWritable<AS::test_in_place>();

        THEN("other parameters can still be used")
        {
            app_state.Set<AS::test_speed>(10);
            REQUIRE(app_state.Get<AS::test_speed>() == 10);
            REQUIRE(notifier_other.count == 1);
        }
    }
}

TEST_CASE("All parameters in a group can be in-place")
{
    using Group = AS::test_in_place_for_a_group;

    ApplicationState app_state;
    CountingNotifier notifier;
    auto listener = app_state.AttachListener<Group>(notifier);

    THEN("they can only be locked, also in subgroups")
    {
        static_assert(CanLock<Group::gregor> && !CanGet<Group::gregor>);
        static_assert(CanLock<Group::samsa> && !CanSet<Group::samsa>);
        static_assert(CanLock<Group::nested::text> && !CanGet<Group::nested::text>);
    }
    AND_THEN("a parameter can opt out")
    {
        static_assert(!CanLock<Group::not_in_place>);

        app_state.Set<Group::not_in_place>(CopyCounted(5));
        REQUIRE(app_state.Get<Group::not_in_place>()->value == 5);
    }
    AND_THEN("they have default values")
    {
        REQUIRE(app_state.LockReadable<Group::gregor>()->count == 3);
        REQUIRE(app_state.LockReadable<Group::samsa>()->count == 3);
        REQUIRE(app_state.LockReadable<Group::nested::text>()->compare("default") == 0);
    }

    WHEN("one is written")
    {
        app_state.LockWritable<Group::gregor>()->count = 10;

        THEN("it has the new value, and the others keep theirs")
        {
            REQUIRE(app_state.LockReadable<Group::gregor>()->count == 10);
            REQUIRE(app_state.LockReadable<Group::samsa>()->count == 3);
        }
        AND_THEN("the listeners of the group are notified")
        {
            REQUIRE(notifier.count == 1);
        }
    }
}

TEST_CASE("In-place parameters are unlocked before the listeners are notified")
{
    class ReadingNotifier : public IEventNotifier
    {
    public:
        explicit ReadingNotifier(ApplicationState& state)
            : m_state(state)
        {
        }

        uint32_t count {0};

    private:
        void Notify() final
        {
            // Hangs if it's still locked
            count = m_state.LockReadable<AS::test_in_place>()->count;
        }

        bool NotifyFromIsr() final
        {
            Notify();
            return false;
        }

        ApplicationState& m_state;
    };

    ApplicationState app_state;
    ReadingNotifier notifier(app_state);
    auto listener = app_state.AttachListener<AS::test_in_place>(notifier);

    app_state.LockWritable<AS::test_in_place>()->count = 10;

    REQUIRE(notifier.count == 10);
}

TEST_CASE("In-place parameters can be written by several threads")
{
    constexpr auto kWrites = 10000;

    ApplicationState app_state;
    app_state.LockWritable<AS::test_in_place>()->count = 0;

    auto writer = [&app_state]() {
        for (auto i = 0; i < kWrites; i++)
        {
            auto data = app_state.LockWritable<AS::test_in_place>();

            // Loses writes if not locked
            const auto count = data->count;
            std::this_thread::yield();
            data->count = count + 1;
        }
    };

    std::thread first(writer);
    std::thread second(writer);
    first.join();
    second.join();

    REQUIRE(app_state.LockReadable<AS::test_in_place>()->count == 2 * kWrites);
}

TEST_CASE("In-place parameters can only be locked, and others can't")
{
    using Writable = decltype(std::declval<ApplicationState&>().LockWritable<AS::test_in_place>());
    using Readable = decltype(std::declval<ApplicationState&>().LockReadable<AS::test_in_place>());

    static_assert(CanLock<AS::test_in_place>);
    static_assert(!CanGet<AS::test_in_place>);
    static_assert(!CanSet<AS::test_in_place>);
    static_assert(!CanSnapshot<AS::test_in_place>);
    static_assert(!CanQueueWrites<AS::test_in_place>);
    static_assert(!CanCache<AS::test_in_place>);
    static_assert(!CanReset<AS::test_in_place>);

    // Also when in a group
    static_assert(!CanSnapshot<AS::test_in_place_group>);
    static_assert(!CanQueueWrites<AS::test_in_place_group>);
    static_assert(!CanCache<AS::test_in_place_group>);
    static_assert(!CanReset<AS::test_in_place_group>);

    static_assert(!CanLock<AS::test_street>);
    static_assert(!CanLock<AS::test_speed>);
    static_assert(CanGet<AS::test_street>);
    static_assert(CanSet<AS::test_street>);
    static_assert(CanSnapshot<AS::test_street>);
    static_assert(CanQueueWrites<AS::test_street>);
    static_assert(CanCache<AS::test_street>);
    static_assert(CanReset<AS::test_street>);
    static_assert(CanGet<AS::test_in_place_group::number>);

    // The value is only writable via LockWritable
    static_assert(std::is_same_v<decltype(*std::declval<Writable&>()), InPlaceData&>);
    static_assert(std::is_same_v<decltype(*std::declval<Readable&>()), const InPlaceData&>);

    // Can't outlive the scope, or leave an unlocked reference behind
    static_assert(!std::is_move_constructible_v<Writable>);
    static_assert(!std::is_move_constructible_v<Readable>);
    static_assert(!CanDereferenceTemporary<Writable>);
    static_assert(!CanDereferenceTemporary<Readable>);
}

TEST_CASE("the build is OK even with parameters not in the application state")
{
    ApplicationState app_state;

    if constexpr (false)
    {
        // This doesn't exist in the application state, but as a parameter
        app_state.Get<AS::test_only_as_a_parameter>();
        app_state.Get<AS::test_group::only_as_a_parameter>();
        (void)app_state.LockReadable<AS::test_in_place_only_as_a_parameter>()->count;
    }
}

TEST_CASE("A demo of the application state functionality")
{
    ApplicationState app_state;

    GIVEN("the case when a stable state is not needed")
    {
        THEN("the state is immediately affected by writes")
        {
            app_state.Set<AS::test_speed>(10);
            REQUIRE(app_state.Get<AS::test_speed>() == 10);
        }
    }

    GIVEN("a situation where the local state must be stable")
    {
        // To ensure snapshot destruction
        {
            auto snapshot = app_state.CheckoutPartialSnapshot<AS::test_speed, AS::test_temperature>();

            THEN("the snapshot can be used to batch writes")
            {
                snapshot.Set<AS::test_speed>(30);

                REQUIRE(app_state.Get<AS::test_speed>() == 0);
                REQUIRE(snapshot.Get<AS::test_speed>() == 30);

                // Note: Compile error since test_millivolts isn't part of the snapshot
                // snapshot.Get<AS::test_millivolts>();
            }

            snapshot.Set<AS::test_speed>(35);
        }
        THEN("the writes are done when the snapshot is destroyed")
        {
            REQUIRE(app_state.Get<AS::test_speed>() == 35);
        }
    }

    GIVEN("the case when multiple values should be changed")
    {
        // To ensure destruction
        {
            auto qw = app_state.CheckoutQueuedWriter<AS::test_temperature, AS::test_millivolts>();

            qw.Set<AS::test_temperature>(45);
            qw.Set<AS::test_millivolts>(3000);

            // Not yet
            THEN("a queued writer can be used, where the values are written on destruction")
            {
                REQUIRE(app_state.Get<AS::test_temperature>() == 0);
                REQUIRE(app_state.Get<AS::test_millivolts>() == 0);
            }
        }
        THEN("the writes are done when the writer is destroyed")
        {
            REQUIRE(app_state.Get<AS::test_temperature>() == 45);
            REQUIRE(app_state.Get<AS::test_millivolts>() == 3000);
        }
    }

    GIVEN("related parameters, in a group of their own")
    {
        // An alternative to a struct parameter, if they should also be usable on their own
        using Server = AS::test_group::server;

        // E.g., in a thread. Listen to (and cache) everything in the group
        CountingNotifier notifier;
        auto listener = app_state.AttachListener<Server>(notifier);
        ApplicationState::PartialReadOnlyCache<Server> state_cache(app_state);

        // E.g., in another thread. Write the parameters together
        auto write_server = [&app_state](const std::string& url, const std::string& id) {
            auto qw = app_state.CheckoutQueuedWriter<Server>();

            qw.Set<Server::url>(url);
            qw.Set<Server::id>(id);
        };

        write_server("https://first", "first");

        THEN("parameters written together give a single notification")
        {
            REQUIRE(notifier.count == 1);
        }

        THEN("the parameters can be read one by one")
        {
            REQUIRE(*app_state.Get<Server::url>() == "https://first");
            REQUIRE(*app_state.Get<Server::id>() == "first");
        }

        THEN("the parameters can be written one by one")
        {
            app_state.Set<Server::id>("second");

            REQUIRE(*app_state.Get<Server::url>() == "https://first");
            REQUIRE(*app_state.Get<Server::id>() == "second");
        }

        THEN("changes are seen per parameter")
        {
            state_cache.Pull();
            app_state.Set<Server::id>("second");

            std::string new_id;
            state_cache.Pull()
                .OnNewValue<Server::url>([](const auto&) { FAIL("The url hasn't changed"); })
                .OnNewValue<Server::id>([&new_id](const auto& id) { new_id = id; });

            REQUIRE(new_id == "second");
        }

        WHEN("the parameters are read one by one during a write")
        {
            auto url = app_state.Get<Server::url>();
            write_server("https://second", "second");
            auto id = app_state.Get<Server::id>();

            THEN("the values might not belong together")
            {
                REQUIRE(*url == "https://first");
                REQUIRE(*id == "second");
            }
        }

        WHEN("the parameters are read via a cache (or snapshot) instead")
        {
            const auto& co = state_cache.Pull();
            auto snapshot = app_state.CheckoutPartialSnapshot<Server>();

            auto cached_url = co.Get<Server::url>();
            auto snapshot_url = snapshot.Get<Server::url>();
            write_server("https://second", "second");

            THEN("the values belong together")
            {
                REQUIRE(cached_url == "https://first");
                REQUIRE(co.Get<Server::id>() == "first");

                REQUIRE(snapshot_url == "https://first");
                REQUIRE(snapshot.Get<Server::id>() == "first");
            }
        }
    }

    GIVEN("a parameter which doesn't exist in the application state")
    {
        THEN("it can be guarded via constexprs")
        {
            if constexpr (false)
            {
                /*
                 * Undefined symbols for architecture x86_64:
                 *   "AS::storage::OrphanNotFound()", referenced from:
                 *       auto& AS::storage::state::GetRef<AS::test_only_as_a_parameter>() in test_application_state.cc.o
                 */
                app_state.Get<AS::test_only_as_a_parameter>();
            }
        }
    }
}

TEST_CASE("Persistent parameters have hashes of their names")
{
    using Persistent = AS::test_persistent;

    // Known FNV-1a values, since the generator has its own implementation
    static_assert(Fnv1aHash("a") == 0xe40c292c);
    static_assert(Fnv1aHash("foobar") == 0xbf9cf968);

    GIVEN("parameters in a persistent group")
    {
        THEN("they have hashes, also in subgroups and when added in other files")
        {
            static_assert(Persistent::number::kNameHash == Fnv1aHash("test_persistent::number"));
            static_assert(Persistent::text::kNameHash == Fnv1aHash("test_persistent::text"));
            static_assert(Persistent::nested::flag::kNameHash ==
                          Fnv1aHash("test_persistent::nested::flag"));
            static_assert(Persistent::extended::kNameHash ==
                          Fnv1aHash("test_persistent::extended"));
        }
        AND_THEN("they are in the list of persistent parameters")
        {
            static_assert(Contains<Persistent::number>(AS::persistent_parameters {}));
            static_assert(Contains<Persistent::text>(AS::persistent_parameters {}));
            static_assert(Contains<Persistent::nested::flag>(AS::persistent_parameters {}));
            static_assert(Contains<Persistent::extended>(AS::persistent_parameters {}));
        }
        AND_THEN("a parameter can opt out")
        {
            static_assert(!HasNameHash<Persistent::not_stored>);
            static_assert(!Contains<Persistent::not_stored>(AS::persistent_parameters {}));
        }
    }

    GIVEN("a parameter which is persistent by itself")
    {
        THEN("it has a hash, and is in the list")
        {
            static_assert(AS::test_persistent_speed::kNameHash ==
                          Fnv1aHash("test_persistent_speed"));
            static_assert(Contains<AS::test_persistent_speed>(AS::persistent_parameters {}));
        }
    }

    GIVEN("other parameters")
    {
        THEN("they have no hash, and aren't in the list")
        {
            static_assert(!HasNameHash<AS::test_speed>);
            static_assert(!HasNameHash<AS::test_group::number>);
            static_assert(!Contains<AS::test_speed>(AS::persistent_parameters {}));
        }
    }

    GIVEN("persistent parameters in the application state")
    {
        ApplicationState app_state;

        THEN("they are used as any other")
        {
            app_state.Set<Persistent::number>(18);
            REQUIRE(app_state.Get<Persistent::number>() == 18);
            REQUIRE(*app_state.Get<Persistent::text>() == "");
        }
    }
}

TEST_SUITE_END();
