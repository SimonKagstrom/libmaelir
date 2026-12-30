#include "mock_event_notifier.hh"
#include "post_office.hh"
#include "thread_fixture.hh"
#include "unittest_messages.hh"

namespace
{

template <typename... Messages>
class ReceiverThread
{
public:
    ReceiverThread(PostOffice<MSG::UnittestMessages>& post_office)
    {
        m_mailbox = post_office.Subscribe<Messages...>(notifier);
    }

    MockEventNotifier notifier;
    std::unique_ptr<Mailbox<MSG::UnittestMessages>> m_mailbox;
};

class Fixture : public ThreadFixture
{
public:
    MAKE_MOCK0(Samsa, void());
    MAKE_MOCK2(Gregor, void(std::string number, std::string name));

    void Collect(Mailbox<MSG::UnittestMessages>& mailbox)
    {
        mailbox.Collect()
            .On<MSG::samsa>([this]() { Samsa(); })
            .On<MSG::gregor>(
                [this](auto gregor) { Gregor(gregor->caller_number, gregor->caller_name); });
    }

    PostOffice<MSG::UnittestMessages> post_office;
};

} // namespace

TEST_SUITE_BEGIN("post_office");

TEST_CASE_FIXTURE(Fixture, "A message which noone listens to simply drops sent messages")
{
    post_office.Send<MSG::gregor>({"id=15", "name"});

    // Hard to verify, but at least no blue smoke
}

TEST_CASE_FIXTURE(Fixture, "messages are not queued up for late listeners")
{
    post_office.Send<MSG::samsa>();

    auto samsa_listener = std::make_unique<ReceiverThread<MSG::samsa>>(post_office);
    FORBID_CALL(*this, Samsa());
    Collect(*samsa_listener->m_mailbox);
}

TEST_CASE_FIXTURE(Fixture, "listeners get notified when they get messages")
{
    auto samsa_listener = std::make_unique<ReceiverThread<MSG::samsa>>(post_office);
    auto gregor_listener = std::make_unique<ReceiverThread<MSG::gregor>>(post_office);
    auto all_listener = std::make_unique<ReceiverThread<MSG::gregor, MSG::samsa>>(post_office);

    WHEN("a message is sent")
    {
        auto r_samsa = NAMED_REQUIRE_CALL(samsa_listener->notifier, Notify());
        auto r_all = NAMED_REQUIRE_CALL(all_listener->notifier, Notify());
        auto r_no_gregor = NAMED_FORBID_CALL(gregor_listener->notifier, Notify());


        post_office.Send<MSG::samsa>();

        THEN("listeners are notified")
        {
            r_samsa = nullptr;
            r_all = nullptr;
        }
        AND_THEN("non-listeners aren't notified")
        {
            r_no_gregor = nullptr;
        }
    }

    WHEN("a mailbox is unregistered")
    {
        samsa_listener = nullptr;

        auto r_all = NAMED_REQUIRE_CALL(all_listener->notifier, Notify());
        post_office.Send<MSG::samsa>();

        THEN("the other is still notified")
        {
            r_all = nullptr;
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "messages can be handled")
{
    auto gregor_listener = std::make_unique<ReceiverThread<MSG::gregor>>(post_office);
    auto samsa_listener = std::make_unique<ReceiverThread<MSG::samsa>>(post_office);
    ALLOW_CALL(gregor_listener->notifier, Notify());
    ALLOW_CALL(samsa_listener->notifier, Notify());

    WHEN("a message is sent to one of the tasks")
    {
        post_office.Send<MSG::gregor>({"id99", "Gregor Samsa"});

        THEN("the other listener doesn't receive it")
        {
            FORBID_CALL(*this, Samsa());
            FORBID_CALL(*this, Gregor(trompeloeil::_, trompeloeil::_));
            Collect(*samsa_listener->m_mailbox);
        }

        THEN("the listener receives it, with contents")
        {
            REQUIRE_CALL(*this, Gregor("id99", "Gregor Samsa"));
            Collect(*gregor_listener->m_mailbox);

            AND_THEN("it's not received twice")
            {
                FORBID_CALL(*this, Gregor(trompeloeil::_, trompeloeil::_));
                Collect(*gregor_listener->m_mailbox);
            }
        }
    }

    WHEN("the empty message is sent")
    {
        post_office.Send<MSG::samsa>();

        THEN("the message can be passed to the handler")
        {
            std::shared_ptr<const MSG::samsa> samsa;

            samsa_listener->m_mailbox->Collect().On<MSG::samsa>(
                [&samsa](auto msg) { samsa = msg; });
            CHECK(samsa);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "multiple messages are handled in order")
{
    auto all_listener = std::make_unique<ReceiverThread<MSG::gregor, MSG::samsa>>(post_office);
    ALLOW_CALL(all_listener->notifier, Notify());
    trompeloeil::sequence seq;

    WHEN("messages of different types come in")
    {
        post_office.Send<MSG::gregor>({"id=15", "name"});
        post_office.Send<MSG::samsa>();

        THEN("all are handled, regardless of the order of the handlers")
        {
            REQUIRE_CALL(*this, Gregor("id=15", "name")).IN_SEQUENCE(seq);
            REQUIRE_CALL(*this, Samsa()).IN_SEQUENCE(seq);

            Collect(*all_listener->m_mailbox);
        }
    }

    WHEN("several messages of the same type come in")
    {
        post_office.Send<MSG::gregor>({"1", "first"});
        post_office.Send<MSG::samsa>();
        post_office.Send<MSG::gregor>({"2", "second"});

        THEN("each is handled with its own contents")
        {
            REQUIRE_CALL(*this, Gregor("1", "first")).IN_SEQUENCE(seq);
            REQUIRE_CALL(*this, Samsa()).IN_SEQUENCE(seq);
            REQUIRE_CALL(*this, Gregor("2", "second")).IN_SEQUENCE(seq);

            Collect(*all_listener->m_mailbox);
        }
    }

    WHEN("a message has no handler")
    {
        post_office.Send<MSG::gregor>({"id=15", "name"});
        post_office.Send<MSG::samsa>();

        THEN("the others are still handled")
        {
            REQUIRE_CALL(*this, Samsa());
            all_listener->m_mailbox->Collect().On<MSG::samsa>([this]() { Samsa(); });

            AND_THEN("the unhandled message is dropped")
            {
                FORBID_CALL(*this, Gregor(trompeloeil::_, trompeloeil::_));
                Collect(*all_listener->m_mailbox);
            }
        }
    }

    WHEN("messages are collected without any handlers")
    {
        post_office.Send<MSG::gregor>({"id=15", "name"});
        post_office.Send<MSG::samsa>();

        all_listener->m_mailbox->Collect();

        THEN("all are dropped")
        {
            FORBID_CALL(*this, Samsa());
            FORBID_CALL(*this, Gregor(trompeloeil::_, trompeloeil::_));
            Collect(*all_listener->m_mailbox);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "messages sent while handling are left for the next collect")
{
    auto all_listener = std::make_unique<ReceiverThread<MSG::gregor, MSG::samsa>>(post_office);
    auto& mailbox = *all_listener->m_mailbox;

    ALLOW_CALL(all_listener->notifier, Notify());
    post_office.Send<MSG::samsa>();

    WHEN("a handler sends to its own mailbox")
    {
        auto r_notify = NAMED_REQUIRE_CALL(all_listener->notifier, Notify());
        FORBID_CALL(*this, Gregor(trompeloeil::_, trompeloeil::_));

        mailbox.Collect().On<MSG::samsa>(
            [this]() { post_office.Send<MSG::gregor>({"later", "name"}); });

        THEN("the receiver is notified, and gets the message on the next collect")
        {
            r_notify = nullptr;

            REQUIRE_CALL(*this, Gregor("later", "name"));
            Collect(mailbox);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "handled messages are freed")
{
    auto all_listener = std::make_unique<ReceiverThread<MSG::gregor, MSG::samsa>>(post_office);
    ALLOW_CALL(all_listener->notifier, Notify());

    std::weak_ptr<const MSG::gregor> handled;
    post_office.Send<MSG::gregor>({"id", "name"});
    post_office.Send<MSG::samsa>();

    WHEN("the messages are collected")
    {
        all_listener->m_mailbox->Collect().On<MSG::gregor>([&handled](auto msg) { handled = msg; });

        THEN("they are no longer referenced by the mailbox")
        {
            CHECK(handled.expired());
        }
    }

    WHEN("the mailbox is destroyed with messages in it")
    {
        // Get hold of a message via another listener, which handles it right away
        auto other = std::make_unique<ReceiverThread<MSG::gregor>>(post_office);
        ALLOW_CALL(other->notifier, Notify());
        post_office.Send<MSG::gregor>({"id2", "name"});
        other->m_mailbox->Collect().On<MSG::gregor>([&handled](auto msg) { handled = msg; });

        // ... the unhandled mailbox still holds it
        REQUIRE_FALSE(handled.expired());

        all_listener = nullptr;

        THEN("the messages are freed")
        {
            CHECK(handled.expired());
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "a mailbox keeps all messages of a burst, and keeps working after it")
{
    constexpr auto kBurstSize = 100;

    auto gregor_listener = std::make_unique<ReceiverThread<MSG::gregor>>(post_office);
    auto& mailbox = *gregor_listener->m_mailbox;
    ALLOW_CALL(gregor_listener->notifier, Notify());

    // Several rounds, so that both of the swapped buffers grow and shrink
    for (auto round = 0; round < 3; round++)
    {
        for (auto i = 0; i < kBurstSize; i++)
        {
            post_office.Send<MSG::gregor>({std::to_string(i), "burst"});
        }

        auto received = 0;
        mailbox.Collect().On<MSG::gregor>([&received](auto msg) {
            REQUIRE(msg->caller_number == std::to_string(received));
            received++;
        });
        REQUIRE(received == kBurstSize);

        // ... and then the common case, a few messages
        for (auto i = 0; i < 2; i++)
        {
            post_office.Send<MSG::gregor>({"small", std::to_string(i)});
            post_office.Send<MSG::gregor>({"small", std::to_string(i + 1)});

            trompeloeil::sequence seq;
            REQUIRE_CALL(*this, Gregor("small", std::to_string(i))).IN_SEQUENCE(seq);
            REQUIRE_CALL(*this, Gregor("small", std::to_string(i + 1))).IN_SEQUENCE(seq);
            Collect(mailbox);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "small trivially copyable messages are sent by value")
{
    static_assert(detail::kIsInlineMessage<MSG::samsa>);
    static_assert(detail::kIsInlineMessage<MSG::grete>);
    static_assert(!detail::kIsInlineMessage<MSG::gregor>, "Not trivially copyable");
    static_assert(!detail::kIsInlineMessage<MSG::apple>, "Too large");
    static_assert(!detail::kIsInlineMessage<MSG::lodger>, "Not trivially copyable");

    auto first = std::make_unique<ReceiverThread<MSG::grete, MSG::apple>>(post_office);
    auto second = std::make_unique<ReceiverThread<MSG::grete, MSG::apple>>(post_office);
    ALLOW_CALL(first->notifier, Notify());
    ALLOW_CALL(second->notifier, Notify());

    std::array<os::shared_ptr<const MSG::grete>, 2> gretes;
    std::array<os::shared_ptr<const MSG::apple>, 2> apples;
    auto collect = [&gretes, &apples](auto& listener, auto i) {
        listener.m_mailbox->Collect()
            .template On<MSG::grete>([&gretes, i](auto msg) { gretes[i] = msg; })
            .template On<MSG::apple>([&apples, i](auto msg) { apples[i] = msg; });
    };

    WHEN("an inline message is sent to two mailboxes")
    {
        post_office.Send<MSG::grete>({1234, 4});
        collect(*first, 0);
        collect(*second, 1);

        THEN("each gets its own copy, also with a shared_ptr handler")
        {
            REQUIRE(gretes[0]);
            REQUIRE(gretes[1]);
            CHECK(gretes[0] != gretes[1]);
            for (const auto& grete : gretes)
            {
                CHECK(grete->violin == 1234);
                CHECK(grete->string == 4);
            }
        }
    }

    WHEN("a heap message is sent to two mailboxes")
    {
        post_office.Send<MSG::apple>({{1, 2, 3, 4}});
        collect(*first, 0);
        collect(*second, 1);

        THEN("they share it")
        {
            REQUIRE(apples[0]);
            CHECK(apples[0] == apples[1]);
            CHECK(apples[0]->bruises == std::array<uint32_t, 4> {1, 2, 3, 4});
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "inline and heap messages are handled by reference, in order")
{
    auto listener = std::make_unique<
        ReceiverThread<MSG::gregor, MSG::samsa, MSG::grete, MSG::apple, MSG::lodger>>(post_office);
    ALLOW_CALL(listener->notifier, Notify());

    std::vector<std::string> handled;
    auto collect = [&handled, &listener]() {
        listener->m_mailbox->Collect()
            .On<MSG::lodger>([&handled](const MSG::lodger& lodger) {
                handled.push_back("lodger " + std::to_string(lodger.number));
            })
            .On<MSG::grete>([&handled](const MSG::grete& grete) {
                handled.push_back("grete " + std::to_string(grete.violin) + "/" +
                                  std::to_string(grete.string));
            })
            .On<MSG::gregor>([&handled](const MSG::gregor& gregor) {
                handled.push_back("gregor " + gregor.caller_number);
            })
            .On<MSG::apple>([&handled](const MSG::apple& apple) {
                handled.push_back("apple " + std::to_string(apple.bruises[3]));
            })
            .On<MSG::samsa>([&handled]() { handled.push_back("samsa"); });
    };

    WHEN("messages of both kinds are interleaved")
    {
        post_office.Send<MSG::grete>({1, 2});
        post_office.Send<MSG::gregor>({"3", "name"});
        post_office.Send<MSG::samsa>();
        post_office.Send<MSG::apple>({{4, 5, 6, 7}});
        post_office.Send<MSG::grete>({8, 9});
        post_office.Send(MSG::lodger(10));
        collect();

        THEN("all are handled with their contents, in the order they were sent")
        {
            CHECK(handled ==
                  std::vector<std::string> {
                      "grete 1/2", "gregor 3", "samsa", "apple 7", "grete 8/9", "lodger 10"});
        }
    }

    WHEN("a burst of inline messages is sent")
    {
        constexpr auto kBurstSize = 50;

        for (auto i = 0; i < kBurstSize; i++)
        {
            post_office.Send<MSG::grete>({static_cast<uint16_t>(i), 0});
        }
        collect();

        THEN("all are kept")
        {
            REQUIRE(handled.size() == kBurstSize);
            CHECK(handled.front() == "grete 0/0");
            CHECK(handled.back() == "grete 49/0");
        }
    }
}

TEST_SUITE_END();
