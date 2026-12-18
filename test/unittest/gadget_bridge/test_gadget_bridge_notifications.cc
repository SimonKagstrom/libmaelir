#include "gadget_bridge_fixture.hh"

TEST_SUITE_BEGIN("gadget_bridge_notifications");

TEST_CASE_FIXTURE(Fixture, "notifications from Gadgetbridge are forwarded")
{
    NullEventNotifier notifier;
    auto mailbox = post_office.Subscribe<MSG::message, MSG::dismiss_message>(notifier);

    std::vector<MSG::message> messages;
    std::vector<MSG::dismiss_message> dismissed;
    auto collect = [&]() {
        mailbox->Collect()
            .On<MSG::message>([&messages](auto msg) { messages.push_back(*msg); })
            .On<MSG::dismiss_message>([&dismissed](auto msg) { dismissed.push_back(*msg); });
    };

    ble_pool.Start("ble");

    WHEN("a notification is received")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"notify\",\"id\":1790422616,\"src\":\"Gmail\",\"title\":"
                   "\"Prisjakt\",\"subject\":\"\",\"sender\":\"\",\"body\":\"Logga in\\nDags\","
                   "\"reply\":true,\"actions\":[{\"title\":\"Archive\"}]})\n");
        DoRunLoop();

        THEN("it is sent as a message")
        {
            collect();
            REQUIRE(messages.size() == 1);
            CHECK(messages[0].id == 1790422616);
            CHECK(messages[0].source == "Gmail");
            CHECK(messages[0].title == "Prisjakt");
            CHECK(messages[0].body == "Logga in\nDags");
            CHECK(dismissed.empty());
        }
    }

    WHEN("a notification without a title is received")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"notify\",\"id\":-2,\"src\":\"SMS Message\",\"title\":\"\","
                   "\"subject\":\"Hello\",\"sender\":\"+46701234567\",\"body\":\"Hi\"})\n");
        DoRunLoop();

        THEN("the sender is the title, and the subject goes first in the body")
        {
            collect();
            REQUIRE(messages.size() == 1);
            CHECK(messages[0].id == static_cast<uint32_t>(-2));
            CHECK(messages[0].title == "+46701234567");
            CHECK(messages[0].body == "Hello\nHi");
        }
    }

    WHEN("a notification without an id is received")
    {
        srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"notify\",\"body\":\"Hi\"})\n");
        DoRunLoop();

        THEN("it is ignored")
        {
            collect();
            CHECK(messages.empty());
            CHECK(dismissed.empty());
        }
    }

    WHEN("a notification with a broken id is received")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"notify\",\"id\":\"Simon\",\"body\":\"Hi\"})\n");
        srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"notify-\",\"id\":\"Simon\"})\n");
        DoRunLoop();

        THEN("they are ignored")
        {
            collect();
            CHECK(messages.empty());
            CHECK(dismissed.empty());
        }
    }

    WHEN("a notification is dismissed on the phone")
    {
        srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"notify-\",\"id\":1790422616})\n");
        DoRunLoop();

        THEN("that is sent as a message")
        {
            collect();
            REQUIRE(dismissed.size() == 1);
            CHECK(dismissed[0].id == 1790422616);
            CHECK(messages.empty());
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "message dismissals are sent to Gadgetbridge")
{
    ble_pool.Start("ble");
    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);

    WHEN("a message is dismissed by the user")
    {
        post_office.Send<MSG::user_dismissed_message>({1790422616});
        DoRunLoop();

        THEN("it's dismissed on the phone as well")
        {
            REQUIRE(srv.notified[tx[0]] ==
                    "{\"t\":\"notify\",\"id\":1790422616,\"n\":\"DISMISS\"}\r\n");
        }
    }

    WHEN("a message with a negative (Java int) id is dismissed")
    {
        post_office.Send<MSG::user_dismissed_message>({static_cast<uint32_t>(-2)});
        DoRunLoop();

        THEN("the id is sent back as negative")
        {
            REQUIRE(srv.notified[tx[0]] == "{\"t\":\"notify\",\"id\":-2,\"n\":\"DISMISS\"}\r\n");
        }
    }
}

TEST_SUITE_END();
