#include "gadget_bridge_fixture.hh"

TEST_SUITE_BEGIN("gadget_bridge_device");

TEST_CASE_FIXTURE(Fixture, "the software version is sent to Gadgetbridge on each connect")
{
    ble_pool.Start("ble");
    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);

    state.Set<AS::software_version>("v1.2-3-gabcdef");
    DoRunLoop();
    CHECK(srv.notified[tx[0]] == "");

    for (auto i = 0; i < 2; i++)
    {
        srv.notified[tx[0]].clear();
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();
        CHECK(srv.notified[tx[0]].contains("{\"t\":\"ver\",\"fw\":\"v1.2-3-gabcdef\"}\r\n"));

        state.Set<AS::bluetooth::connected>(false);
        DoRunLoop();
    }
}

TEST_CASE_FIXTURE(Fixture, "an unknown software version isn't sent to Gadgetbridge")
{
    ble_pool.Start("ble");
    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);

    state.Set<AS::bluetooth::connected>(true);
    DoRunLoop();

    CHECK_FALSE(srv.notified[tx[0]].contains("\"ver\""));
}

TEST_CASE_FIXTURE(Fixture, "Gadgetbridge isn't asked for the position of the phone")
{
    ble_pool.Start("ble");

    SUBCASE("without a position")
    {
    }
    SUBCASE("with a position from the GPS here")
    {
        state.Set<AS::gps::status>(GpsStatus::kPositionValid);
    }

    srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"is_gps_active\"})\n");
    DoRunLoop();

    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);
    REQUIRE(srv.notified[tx[0]] == "{\"t\":\"gps_power\",\"status\":false}\r\n");
}

TEST_CASE_FIXTURE(Fixture, "the phone can be found via Gadgetbridge")
{
    ble_pool.Start("ble");
    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);

    state.Set<AS::bluetooth::connected>(true);
    DoRunLoop();
    srv.notified[tx[0]].clear();

    post_office.Send<MSG::find_phone>({});
    DoRunLoop();

    CHECK(srv.notified[tx[0]] == "{\"t\":\"findPhone\",\"n\":true}\r\n");
}

TEST_CASE_FIXTURE(Fixture, "the phone can look for the device via Gadgetbridge")
{
    NullEventNotifier notifier;
    auto mailbox = post_office.Subscribe<MSG::find_device>(notifier);

    std::vector<bool> found;
    auto inject = [&](const char* line) {
        srv.Inject(kRxCharacteristicUuid, line);
        DoRunLoop();
        mailbox->Collect().On<MSG::find_device>(
            [&found](const MSG::find_device& msg) { found.push_back(msg.active); });
    };

    ble_pool.Start("ble");

    WHEN("the search is started and stopped")
    {
        inject("\x10GB({\"t\":\"find\",\"n\":true})\n");
        CHECK(found == std::vector {true});

        inject("\x10GB({\"t\":\"find\",\"n\":false})\n");
        CHECK(found == std::vector {true, false});
    }

    WHEN("the state is missing or invalid")
    {
        inject("\x10GB({\"t\":\"find\"})\n");
        inject("\x10GB({\"t\":\"find\",\"n\":\"yes\"})\n");

        THEN("it's ignored")
        {
            CHECK(found.empty());
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the battery state of charge is sent to Gadgetbridge")
{
    ble_pool.Start("ble");
    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);

    WHEN("the state of charge changes while disconnected")
    {
        state.Set<AS::battery::soc>(80);
        DoRunLoop();
        state.Set<AS::battery::soc>(75);
        DoRunLoop();

        THEN("nothing is sent")
        {
            CHECK(srv.notified[tx[0]] == "");
        }

        AND_WHEN("the phone connects")
        {
            state.Set<AS::bluetooth::connected>(true);
            DoRunLoop();

            THEN("only the latest value is sent")
            {
                CHECK(srv.notified[tx[0]] ==
                      std::string("{\"t\":\"status\",\"bat\":75,\"chg\":0}\r\n") + kWeatherRequest);
            }
        }
    }

    WHEN("the phone is connected")
    {
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();

        THEN("the state of charge is sent, also when not yet known")
        {
            CHECK(srv.notified[tx[0]] ==
                  std::string("{\"t\":\"status\",\"bat\":0,\"chg\":0}\r\n") + kWeatherRequest);
        }

        srv.notified[tx[0]].clear();

        AND_WHEN("the state of charge changes")
        {
            state.Set<AS::battery::soc>(75);
            DoRunLoop();

            THEN("it's sent as a number, like the Bangle.js does")
            {
                REQUIRE(srv.notified[tx[0]] == "{\"t\":\"status\",\"bat\":75,\"chg\":0}\r\n");
            }

            AND_WHEN("it's set to the same value again")
            {
                srv.notified[tx[0]].clear();
                state.Set<AS::battery::soc>(75);
                DoRunLoop();

                THEN("nothing more is sent")
                {
                    CHECK(srv.notified[tx[0]] == "");
                }
            }

            AND_WHEN("it changes again")
            {
                srv.notified[tx[0]].clear();
                state.Set<AS::battery::soc>(74);
                DoRunLoop();

                THEN("the new value is sent")
                {
                    CHECK(srv.notified[tx[0]] == "{\"t\":\"status\",\"bat\":74,\"chg\":0}\r\n");
                }
            }

            AND_WHEN("the phone reconnects, with the same state of charge")
            {
                srv.notified[tx[0]].clear();
                state.Set<AS::bluetooth::connected>(false);
                DoRunLoop();

                THEN("nothing is sent on the disconnect")
                {
                    CHECK(srv.notified[tx[0]] == "");
                }

                state.Set<AS::bluetooth::connected>(true);
                DoRunLoop();

                THEN("it's sent again on the connect")
                {
                    CHECK(srv.notified[tx[0]] ==
                          std::string("{\"t\":\"status\",\"bat\":75,\"chg\":0}\r\n") +
                              kWeatherRequest);
                }
            }
        }

        AND_WHEN("the state of charge changes to the extremes")
        {
            state.Set<AS::battery::soc>(100);
            DoRunLoop();
            state.Set<AS::battery::soc>(1);
            DoRunLoop();
            state.Set<AS::battery::soc>(0);
            DoRunLoop();

            THEN("all are sent, in order")
            {
                CHECK(srv.notified[tx[0]] == "{\"t\":\"status\",\"bat\":100,\"chg\":0}\r\n"
                                             "{\"t\":\"status\",\"bat\":1,\"chg\":0}\r\n"
                                             "{\"t\":\"status\",\"bat\":0,\"chg\":0}\r\n");
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the charging state is sent to Gadgetbridge")
{
    ble_pool.Start("ble");
    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);

    state.Set<AS::battery::soc>(50);
    state.Set<AS::bluetooth::connected>(true);
    DoRunLoop();
    srv.notified[tx[0]].clear();

    WHEN("charging starts")
    {
        state.Set<AS::battery::charging>(true);
        DoRunLoop();

        THEN("it's sent as 1, like the Bangle.js does")
        {
            CHECK(srv.notified[tx[0]] == "{\"t\":\"status\",\"bat\":50,\"chg\":1}\r\n");
        }

        AND_WHEN("charging stops")
        {
            srv.notified[tx[0]].clear();
            state.Set<AS::battery::charging>(false);
            DoRunLoop();

            THEN("it's sent as 0")
            {
                CHECK(srv.notified[tx[0]] == "{\"t\":\"status\",\"bat\":50,\"chg\":0}\r\n");
            }
        }
    }

    WHEN("charging starts and the state of charge changes at the same time")
    {
        state.Set<AS::battery::charging>(true);
        state.Set<AS::battery::soc>(51);
        DoRunLoop();

        THEN("a single status is sent")
        {
            CHECK(srv.notified[tx[0]] == "{\"t\":\"status\",\"bat\":51,\"chg\":1}\r\n");
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "steps are sent to Gadgetbridge")
{
    ble_pool.Start("ble");
    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);

    WHEN("the phone is connected")
    {
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();
        srv.notified[tx[0]].clear();

        AND_WHEN("steps are reported")
        {
            post_office.Send<MSG::send_steps>({.steps = 42, .utc = 1798279200});
            DoRunLoop();

            THEN("they are sent as an activity sample, with the time in milliseconds")
            {
                CHECK(srv.notified[tx[0]] == "{\"t\":\"act\",\"ts\":1798279200000,\"stp\":42}\r\n");
            }

            AND_WHEN("more steps are reported")
            {
                srv.notified[tx[0]].clear();
                post_office.Send<MSG::send_steps>({.steps = 7});
                DoRunLoop();

                THEN("only the new steps are sent, without the time if unknown")
                {
                    CHECK(srv.notified[tx[0]] == "{\"t\":\"act\",\"stp\":7}\r\n");
                }
            }
        }

        AND_WHEN("zero steps are reported")
        {
            post_office.Send<MSG::send_steps>({.steps = 0});
            DoRunLoop();

            THEN("an activity sample is still sent")
            {
                CHECK(srv.notified[tx[0]] == "{\"t\":\"act\",\"stp\":0}\r\n");
            }
        }
    }

    WHEN("steps are reported while disconnected")
    {
        post_office.Send<MSG::send_steps>({.steps = 10, .utc = 1798279200});
        DoRunLoop();
        post_office.Send<MSG::send_steps>({.steps = 0, .utc = 1798279800});
        DoRunLoop();
        post_office.Send<MSG::send_steps>({.steps = 5, .utc = 1798280400});
        DoRunLoop();

        THEN("nothing is sent")
        {
            CHECK(srv.notified[tx[0]] == "");
        }

        AND_WHEN("the phone connects")
        {
            state.Set<AS::bluetooth::connected>(true);
            DoRunLoop();

            THEN("they are sent with their times, except the zero, after the status and requests")
            {
                CHECK(srv.notified[tx[0]] ==
                      std::string("{\"t\":\"status\",\"bat\":0,\"chg\":0}\r\n") + kWeatherRequest +
                          "{\"t\":\"act\",\"ts\":1798279200000,\"stp\":10}\r\n"
                          "{\"t\":\"act\",\"ts\":1798280400000,\"stp\":5}\r\n");
            }

            AND_WHEN("the phone reconnects")
            {
                state.Set<AS::bluetooth::connected>(false);
                DoRunLoop();
                srv.notified[tx[0]].clear();
                state.Set<AS::bluetooth::connected>(true);
                DoRunLoop();

                THEN("the steps are not sent again")
                {
                    CHECK(srv.notified[tx[0]] ==
                          std::string("{\"t\":\"status\",\"bat\":0,\"chg\":0}\r\n") +
                              kWeatherRequest);
                }
            }
        }
    }

    WHEN("more steps than there's room for are reported while disconnected")
    {
        constexpr auto kCount = static_cast<uint32_t>(GadgetBridgeDevice::kMaxUnsentSteps);

        for (auto i = 1u; i <= kCount + 2; i++)
        {
            post_office.Send<MSG::send_steps>({.steps = 100, .utc = i * 600});
            DoRunLoop();
        }
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();

        THEN("the last ones are summed")
        {
            CHECK(srv.notified[tx[0]].contains("{\"t\":\"act\",\"ts\":600000,\"stp\":100}\r\n"));
            CHECK(srv.notified[tx[0]].ends_with(
                "{\"t\":\"act\",\"ts\":" + std::to_string(kCount * 600) + "000,\"stp\":300}\r\n"));
        }
    }

    WHEN("the phone connects without unsent steps")
    {
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();

        THEN("no activity sample is sent")
        {
            CHECK(srv.notified[tx[0]] ==
                  std::string("{\"t\":\"status\",\"bat\":0,\"chg\":0}\r\n") + kWeatherRequest);
        }
    }
}

TEST_SUITE_END();
