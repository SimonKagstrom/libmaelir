#include "shared_ptr.hh"
#include "test.hh"

#include <thread>
#include <vector>

// The own implementation (used on Zephyr), not the os:: alias, which is std:: here
using os::detail::LoadShared;
using os::detail::make_shared;
using os::detail::shared_ptr;
using os::detail::static_pointer_cast;
using os::detail::StoreShared;

namespace
{

struct Tracked
{
    Tracked(int& destroyed, int value)
        : destroyed(destroyed)
        , value(value)
    {
    }

    ~Tracked()
    {
        destroyed++;
    }

    int& destroyed;
    int value;
};

} // namespace

TEST_SUITE_BEGIN("shared_ptr");

TEST_CASE("an empty shared_ptr")
{
    shared_ptr<int> a;
    shared_ptr<int> b = nullptr;

    CHECK(!a);
    CHECK(a.get() == nullptr);
    CHECK(a.use_count() == 0);
    CHECK(a == nullptr);
    CHECK(a == b);

    WHEN("it's copied, moved and reset")
    {
        auto c = a;
        auto d = std::move(b);
        c.reset();

        THEN("they are all still empty")
        {
            CHECK(!c);
            CHECK(!d);
            CHECK(c.use_count() == 0);
        }
    }
}

TEST_CASE("the object is destroyed when the last reference is dropped")
{
    auto destroyed = 0;

    auto a = make_shared<Tracked>(destroyed, 5);
    REQUIRE(a);
    CHECK(a->value == 5);
    CHECK((*a).value == 5);
    CHECK(a.use_count() == 1);

    {
        auto b = a;
        auto c = b;

        CHECK(a.use_count() == 3);
        CHECK(a == c);
        CHECK(c->value == 5);
    }
    CHECK(a.use_count() == 1);
    CHECK(destroyed == 0);

    a.reset();
    CHECK(destroyed == 1);
    CHECK(!a);
}

TEST_CASE("a moved-from shared_ptr is empty")
{
    auto destroyed = 0;
    auto a = make_shared<Tracked>(destroyed, 1);

    auto b = std::move(a);
    CHECK(!a);
    CHECK(b.use_count() == 1);

    shared_ptr<Tracked> c;
    c = std::move(b);
    CHECK(!b);
    CHECK(c.use_count() == 1);
    CHECK(destroyed == 0);
}

TEST_CASE("assignment releases the old object")
{
    auto destroyed_a = 0;
    auto destroyed_b = 0;

    auto a = make_shared<Tracked>(destroyed_a, 1);
    auto b = make_shared<Tracked>(destroyed_b, 2);

    a = b;
    CHECK(destroyed_a == 1);
    CHECK(destroyed_b == 0);
    CHECK(a->value == 2);
    CHECK(b.use_count() == 2);

    WHEN("it's assigned to itself")
    {
        auto& self = a;
        a = self;

        THEN("nothing changes")
        {
            CHECK(destroyed_b == 0);
            CHECK(a.use_count() == 2);
        }
    }

    WHEN("nullptr is assigned")
    {
        a = nullptr;
        b = nullptr;

        THEN("the object is destroyed")
        {
            CHECK(destroyed_b == 1);
        }
    }
}

TEST_CASE("conversions to const, to const void and back")
{
    auto destroyed = 0;
    auto a = make_shared<Tracked>(destroyed, 3);

    shared_ptr<const Tracked> as_const = a;
    shared_ptr<const void> as_void = as_const;

    CHECK(a.use_count() == 3);
    CHECK(as_const == a);
    CHECK(as_void.get() == a.get());

    auto back = static_pointer_cast<const Tracked>(as_void);
    CHECK(back->value == 3);
    CHECK(a.use_count() == 4);

    WHEN("an empty pointer is cast")
    {
        auto empty = static_pointer_cast<const Tracked>(shared_ptr<const void>());

        THEN("the result is empty")
        {
            CHECK(!empty);
        }
    }

    WHEN("the original is dropped")
    {
        a.reset();
        as_const.reset();
        back.reset();

        THEN("the type-erased pointer keeps it alive, and destroys it as the right type")
        {
            CHECK(destroyed == 0);
            as_void.reset();
            CHECK(destroyed == 1);
        }
    }

    WHEN("converted by moving")
    {
        shared_ptr<const void> moved = std::move(a);

        THEN("the count is unchanged")
        {
            CHECK(!a);
            CHECK(moved.use_count() == 4);
        }
    }
}

TEST_CASE("make_shared of a const type")
{
    auto destroyed = 0;
    {
        auto a = make_shared<const Tracked>(destroyed, 7);
        CHECK(a->value == 7);
    }
    CHECK(destroyed == 1);
}

TEST_CASE("the shared_ptr can be stored and loaded atomically")
{
    auto destroyed_a = 0;
    auto destroyed_b = 0;

    auto stored = make_shared<Tracked>(destroyed_a, 1);
    auto loaded = LoadShared(stored);

    CHECK(loaded == stored);
    CHECK(stored.use_count() == 2);

    StoreShared(stored, make_shared<Tracked>(destroyed_b, 2));
    CHECK(stored->value == 2);
    CHECK(stored.use_count() == 1);

    // Still held by the loaded copy
    CHECK(destroyed_a == 0);
    CHECK(loaded->value == 1);

    loaded.reset();
    CHECK(destroyed_a == 1);
    CHECK(destroyed_b == 0);
}

TEST_CASE("concurrent copies of the same shared_ptr")
{
    constexpr auto kThreads = 4;
    constexpr auto kIterations = 20000;

    auto destroyed = 0;
    auto a = make_shared<Tracked>(destroyed, 1);

    std::vector<std::thread> threads;
    for (auto i = 0; i < kThreads; i++)
    {
        threads.emplace_back([&a]() {
            for (auto j = 0; j < kIterations; j++)
            {
                auto copy = a;
                shared_ptr<const void> erased = copy;
            }
        });
    }
    for (auto& thread : threads)
    {
        thread.join();
    }

    CHECK(a.use_count() == 1);
    CHECK(destroyed == 0);
    a.reset();
    CHECK(destroyed == 1);
}

TEST_CASE("concurrent loads while another thread stores")
{
    constexpr auto kIterations = 20000;

    auto stored = make_shared<int>(0);

    std::thread writer([&stored]() {
        for (auto i = 1; i <= kIterations; i++)
        {
            StoreShared(stored, make_shared<int>(i));
        }
    });

    // Each load must see a live value. With ASan, a use-after-free is caught here
    auto last = 0;
    auto in_order = true;
    for (auto i = 0; i < kIterations; i++)
    {
        auto value = *LoadShared(stored);
        in_order = in_order && value >= last;
        last = value;
    }
    writer.join();

    CHECK(in_order);
    CHECK(*stored == kIterations);
    CHECK(stored.use_count() == 1);
}

TEST_SUITE_END();
