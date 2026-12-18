#include "gadget_bridge_fixture.hh"

TEST_SUITE_BEGIN("gadget_bridge_calls");

TEST_CASE_FIXTURE(Fixture, "call events from Gadgetbridge are forwarded")
{
    NullEventNotifier notifier;
    auto mailbox =
        post_office.Subscribe<MSG::incoming_call, MSG::call_ended, MSG::call_started>(notifier);

    std::vector<MSG::incoming_call> calls;
    auto ended = 0;
    auto started = 0;
    auto collect = [&]() {
        mailbox->Collect()
            .On<MSG::incoming_call>([&calls](auto call) { calls.push_back(*call); })
            .On<MSG::call_ended>([&ended]() { ended++; })
            .On<MSG::call_started>([&started]() { started++; });
    };

    ble_pool.Start("ble");

    WHEN("an incoming call is received")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"call\",\"cmd\":\"incoming\",\"name\":\"Gregor "
                   "Samsa\",\"number\":\"+46701234567\"})\n");
        DoRunLoop();

        THEN("the caller is sent as a message")
        {
            collect();
            REQUIRE(calls.size() == 1);
            CHECK(calls[0].caller_name == "Gregor Samsa");
            CHECK(calls[0].caller_number == "+46701234567");
            CHECK(ended == 0);
        }
        AND_THEN("the call ongoing status is updated")
        {
            CHECK(state.Get<AS::call_ongoing>() == true);
        }

        AND_WHEN("the call ends")
        {
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"call\",\"cmd\":\"end\",\"name\":\"\",\"number\":\"\"})\n");
            DoRunLoop();

            THEN("that is sent as a message, after the incoming call")
            {
                collect();
                CHECK(calls.size() == 1);
                CHECK(ended == 1);
            }
            AND_THEN("the call ongoing status is updated")
            {
                CHECK(state.Get<AS::call_ongoing>() == false);
            }
        }
    }

    WHEN("the call is answered")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"call\",\"cmd\":\"start\",\"name\":\"\",\"number\":\"\"})\n");
        DoRunLoop();

        THEN("that is sent as a message")
        {
            collect();
            CHECK(started == 1);
            CHECK(calls.empty());
            CHECK(ended == 0);
        }
        AND_THEN("the call is ongoing")
        {
            CHECK(state.Get<AS::call_ongoing>() == true);
        }
    }

    WHEN("the phone makes a call")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"call\",\"cmd\":\"outgoing\",\"name\":\"Gregor "
                   "Samsa\",\"number\":\"+46701234567\"})\n");
        DoRunLoop();

        THEN("the call is ongoing")
        {
            CHECK(state.Get<AS::call_ongoing>() == true);
        }
        AND_THEN("it's not shown as an incoming call")
        {
            collect();
            CHECK(calls.empty());
            CHECK(started == 0);
            CHECK(ended == 0);
        }

        AND_WHEN("the call ends")
        {
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"call\",\"cmd\":\"end\",\"name\":\"\",\"number\":\"\"})\n");
            DoRunLoop();

            THEN("the call is no longer ongoing")
            {
                CHECK(state.Get<AS::call_ongoing>() == false);
            }
        }

        AND_WHEN("the end is lost")
        {
            AdvanceTimeAndRunLoop(GadgetBridgeCalls::kCallTimeout - 1s);
            REQUIRE(state.Get<AS::call_ongoing>() == true);

            AdvanceTimeAndRunLoop(1s);

            THEN("the call is ended after the timeout")
            {
                CHECK(state.Get<AS::call_ongoing>() == false);
                collect();
                CHECK(ended == 1);
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "call control is sent to Gadgetbridge")
{
    ble_pool.Start("ble");
    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);

    WHEN("the call is answered")
    {
        post_office.Send<MSG::answer_call>();
        DoRunLoop();

        THEN("accept is sent")
        {
            REQUIRE(srv.notified[tx[0]] == "{\"t\":\"call\",\"n\":\"accept\"}\r\n");
        }
    }

    WHEN("the call is declined")
    {
        post_office.Send<MSG::decline_call>();
        DoRunLoop();

        THEN("reject is sent")
        {
            REQUIRE(srv.notified[tx[0]] == "{\"t\":\"call\",\"n\":\"reject\"}\r\n");
        }
    }

    WHEN("the call is hung up")
    {
        post_office.Send<MSG::hangup_call>();
        DoRunLoop();

        THEN("end is sent")
        {
            REQUIRE(srv.notified[tx[0]] == "{\"t\":\"call\",\"n\":\"end\"}\r\n");
        }
    }
}

TEST_SUITE_END();
