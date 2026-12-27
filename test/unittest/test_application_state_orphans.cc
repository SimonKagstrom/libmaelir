#include "application_state.hh"
#include "test.hh"

#include <string>
#include <vector>

namespace
{

template <typename T>
concept CanQueueWrites = requires(ApplicationState& state) { state.CheckoutQueuedWriter<T>(); };

template <typename T>
concept CanCache = requires { typename ApplicationState::PartialReadOnlyCache<T>; };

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

TEST_SUITE_BEGIN("application_state_orphans");

TEST_CASE("Orphans are declared, but not present in the application state")
{
    static_assert(AS::test_speed::IsPresent());
    static_assert(AS::test_group::number::IsPresent());
    static_assert(AS::test_in_place::IsPresent());

    static_assert(!AS::test_only_as_a_parameter::IsPresent());
    static_assert(!AS::test_text_only_as_a_parameter::IsPresent());
    static_assert(!AS::test_group::only_as_a_parameter::IsPresent());
    static_assert(!AS::test_in_place_only_as_a_parameter::IsPresent());
}

TEST_CASE("Orphans are left out of lists of parameters")
{
    using Speed = AS::expand<AS::parameter_list, AS::test_speed, AS::test_only_as_a_parameter>;
    static_assert(std::is_same_v<Speed, AS::parameter_list<AS::test_speed>>);

    using None = AS::
        expand<AS::parameter_list, AS::test_only_as_a_parameter, AS::test_text_only_as_a_parameter>;
    static_assert(std::is_same_v<None, AS::parameter_list<>>);

    // Also from groups
    using Group = AS::expand<AS::parameter_list, AS::test_group>;
    static_assert(Contains<AS::test_group::number>(Group {}));
    static_assert(!Contains<AS::test_group::only_as_a_parameter>(Group {}));
}

TEST_CASE("In-place orphans can't be in lists, as when present")
{
    static_assert(!CanCache<AS::test_in_place_only_as_a_parameter>);
    static_assert(!CanQueueWrites<AS::test_in_place_only_as_a_parameter>);
}

// A test case is a regular function, where a discarded branch is still compiled
TEST_CASE("Code using orphans compiles when guarded by IsPresent()")
{
    ApplicationState state;
    ApplicationState::PartialReadOnlyCache<AS::test_speed, AS::test_text_only_as_a_parameter> cache(
        state);
    size_t text_length = 0;

    if constexpr (AS::test_text_only_as_a_parameter::IsPresent())
    {
        // As the type of the parameter, i.e., a pointer to a string
        text_length = state.Get<AS::test_text_only_as_a_parameter>()->size();
        state.Set<AS::test_text_only_as_a_parameter>("text");

        const auto& changes = cache.Pull();
        changes.OnNewValue<AS::test_text_only_as_a_parameter>(
            [&text_length](const auto& text) { text_length = text.size(); });
        text_length = cache.Get<AS::test_text_only_as_a_parameter>().size();

        auto qw = state.CheckoutQueuedWriter<AS::test_speed, AS::test_text_only_as_a_parameter>();
        qw.Set<AS::test_text_only_as_a_parameter>("text");

        auto snapshot =
            state.CheckoutPartialSnapshot<AS::test_speed, AS::test_text_only_as_a_parameter>();
        text_length = snapshot.Get<AS::test_text_only_as_a_parameter>().size();
    }
    if constexpr (AS::test_in_place_only_as_a_parameter::IsPresent())
    {
        (void)state.LockReadable<AS::test_in_place_only_as_a_parameter>()->count;
    }

    if constexpr (AS::test_speed::IsPresent())
    {
        state.Set<AS::test_speed>(7);
        cache.Pull();
        CHECK(cache.Get<AS::test_speed>() == 7);
    }
    CHECK(text_length == 0);
}

TEST_CASE("Lists with orphans have the parameters which are present")
{
    ApplicationState state;

    GIVEN("a cache of an orphan and a present parameter")
    {
        ApplicationState::PartialReadOnlyCache<AS::test_text_only_as_a_parameter, AS::test_speed>
            cache(state);

        WHEN("the present one changes")
        {
            state.Set<AS::test_speed>(3);

            THEN("it's pulled")
            {
                auto speed = 0;
                cache.Pull().OnNewValue<AS::test_speed>([&speed](auto value) { speed = value; });

                CHECK(speed == 3);
            }
        }
    }

    GIVEN("a queued writer of an orphan and a present parameter")
    {
        {
            auto qw = state.CheckoutQueuedWriter<AS::test_only_as_a_parameter, AS::test_speed>();
            qw.Set<AS::test_speed>(4);
        }

        THEN("the present one is written")
        {
            CHECK(state.Get<AS::test_speed>() == 4);
        }
    }

    GIVEN("a listener of an orphan and a present parameter")
    {
        CountingNotifier notifier;
        auto cookie = state.AttachListener<AS::test_only_as_a_parameter, AS::test_speed>(notifier);

        WHEN("the present one changes")
        {
            state.Set<AS::test_speed>(5);

            THEN("the listener is notified")
            {
                CHECK(notifier.count == 1);
            }
        }
    }
}

TEST_CASE("Lists of only orphans can be used, but have nothing")
{
    ApplicationState state;

    ApplicationState::PartialReadOnlyCache<AS::test_only_as_a_parameter> cache(state);
    cache.Pull();

    {
        auto qw = state.CheckoutQueuedWriter<AS::test_only_as_a_parameter>();
        auto snapshot = state.CheckoutPartialSnapshot<AS::test_group::only_as_a_parameter>();
    }
    state.Reset<AS::test_only_as_a_parameter, AS::test_text_only_as_a_parameter>();

    CHECK(state.Get<AS::test_speed>() == 0);
}

TEST_CASE("A listener of only orphans isn't attached")
{
    ApplicationState state;
    std::vector<ListenerCookie> orphan_cookies;
    CountingNotifier orphan_notifier;

    // Each would otherwise take a listener slot
    for (auto i = 0; i < kMaxApplicationStateListeners; i++)
    {
        orphan_cookies.push_back(
            state.AttachListener<AS::test_only_as_a_parameter, AS::test_group::only_as_a_parameter>(
                orphan_notifier));
    }

    WHEN("a listener of a present parameter is attached")
    {
        CountingNotifier notifier;
        auto cookie = state.AttachListener<AS::test_speed>(notifier);

        THEN("it's notified of changes, since there's a slot left")
        {
            state.Set<AS::test_speed>(1);

            CHECK(notifier.count == 1);
            CHECK(orphan_notifier.count == 0);
        }
    }
}

TEST_SUITE_END();
