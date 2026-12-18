#include "gadget_bridge_fixture.hh"
#include "gadget_bridge_parse.hh"
#include "line_collector.hh"

TEST_SUITE_BEGIN("gadget_bridge");

TEST_CASE("the line collector splits data into lines")
{
    LineCollector collector;

    WHEN("a line is split over several chunks")
    {
        collector.Push("GB({\"t\":");
        REQUIRE(collector.Poll() == std::nullopt);
        collector.Push("\"notify\"})\n");

        THEN("it's returned once complete")
        {
            REQUIRE(collector.Poll() == "GB({\"t\":\"notify\"})");
            REQUIRE(collector.Poll() == std::nullopt);
        }
    }

    WHEN("a chunk contains the end of one line and the start of another")
    {
        collector.Push("first\nsec");
        collector.Push("ond\n");

        THEN("both lines are returned")
        {
            REQUIRE(collector.Poll() == "first");
            REQUIRE(collector.Poll() == "second");
            REQUIRE(collector.Poll() == std::nullopt);
        }
    }
}

TEST_CASE("the line collector bounds the buffered data")
{
    LineCollector collector {8};

    WHEN("a line up to the limit arrives in chunks")
    {
        collector.Push("1234");
        collector.Push("5678\n");

        THEN("it's returned")
        {
            REQUIRE(collector.Poll() == "12345678");
        }
    }

    WHEN("more than the limit is buffered without a newline")
    {
        collector.Push("0123");
        collector.Push("456789");

        THEN("it's discarded")
        {
            REQUIRE(collector.Poll() == std::nullopt);

            AND_WHEN("the rest of the line arrives")
            {
                collector.Push("ab\nnext\n");

                THEN("only the rest is returned, which the protocol then ignores as invalid")
                {
                    REQUIRE(collector.Poll() == "ab");
                    REQUIRE(collector.Poll() == "next");
                }
            }
        }
    }

    WHEN("a longer line arrives in a single chunk, with its newline")
    {
        collector.Push("0123456789\n");

        THEN("it's returned, since the limit is for data waiting for a newline")
        {
            REQUIRE(collector.Poll() == "0123456789");
        }
    }
}

TEST_CASE("gadgetbridge lines are parsed into json")
{
    WHEN("a GB message arrives")
    {
        auto json = gadget_bridge::ParseLine(
            "\x10GB({\"t\":\"notify\",\"id\":1,\"body\":\"Hall\\xe5\"})");

        THEN("it's parsed, including JavaScript escapes")
        {
            REQUIRE(json);
            CHECK(json->Get<std::string>("t") == "notify");
            CHECK(json->Get<int64_t>("id") == 1);
            CHECK(json->Get<std::string>("body") == "Hall\u00e5");
        }
    }

    WHEN("Olsmässgatan arrives")
    {
        auto json = gadget_bridge::ParseLine("\x10GB({\"t\":\"nav\",\"instr\":\"towards "
                                                    "Olsm\xe4ssgatan\",\"distance\":\"0\xa0m\","
                                                    "\"action\":\"continue\",\"eta\":\"13:38\"})");
        THEN("it's parsed correctly")
        {
            REQUIRE(json);
            CHECK(json->Get<std::string>("t") == "nav");
            CHECK(json->Get<std::string>("instr") == "towards Olsmässgatan");
            // Non-breaking space
            CHECK(json->Get<std::string>("distance") == "0 m");
            CHECK(json->Get<std::string>("action") == "continue");
            CHECK(json->Get<std::string>("eta") == "13:38");
        }
    }

    WHEN("other JavaScript arrives")
    {
        THEN("it's ignored")
        {
            REQUIRE(gadget_bridge::ParseLine("\x10setTime(1234);E.setTimeZone(2.0);") ==
                    std::nullopt);
            REQUIRE(gadget_bridge::ParseLine("GB({broken)") == std::nullopt);
        }
    }
}

TEST_CASE("gadgetbridge time lines are parsed")
{
    // As sent by Gadgetbridge (BangleJSDeviceSupport), with the settings update at the end
    constexpr auto kSettings = "(s=>{s&&(s.timezone=2.0)&&require('Storage').write('setting.json',"
                               "s);})(require('Storage').readJSON('setting.json',1))";

    WHEN("a time line with a timezone arrives")
    {
        auto time = gadget_bridge::ParseSetTime(
            std::string("\x10setTime(1729771234);E.setTimeZone(2.0);") + kSettings);

        THEN("both are parsed, with the timezone in minutes")
        {
            REQUIRE(time);
            CHECK(time->utc == 1729771234);
            REQUIRE(time->timezone_minutes);
            CHECK(*time->timezone_minutes == 120);
        }
    }

    WHEN("timezones with fractional hours arrive")
    {
        auto india = gadget_bridge::ParseSetTime("setTime(1);E.setTimeZone(5.5);");
        auto nepal = gadget_bridge::ParseSetTime("setTime(1);E.setTimeZone(5.75);");
        auto newfoundland = gadget_bridge::ParseSetTime("setTime(1);E.setTimeZone(-3.5);");
        auto utc = gadget_bridge::ParseSetTime("setTime(1);E.setTimeZone(0.0);");
        auto integer = gadget_bridge::ParseSetTime("setTime(1);E.setTimeZone(-8);");

        THEN("they are converted to minutes")
        {
            REQUIRE(india);
            REQUIRE(nepal);
            REQUIRE(newfoundland);
            REQUIRE(utc);
            REQUIRE(integer);
            CHECK(india->timezone_minutes == 330);
            CHECK(nepal->timezone_minutes == 345);
            CHECK(newfoundland->timezone_minutes == -210);
            CHECK(utc->timezone_minutes == 0);
            CHECK(integer->timezone_minutes == -480);
        }
    }

    WHEN("a time line without a timezone arrives")
    {
        auto time = gadget_bridge::ParseSetTime("\x10setTime(1729771234);");

        THEN("only the time is parsed")
        {
            REQUIRE(time);
            CHECK(time->utc == 1729771234);
            CHECK(time->timezone_minutes == std::nullopt);
        }
    }

    WHEN("a time line with a broken timezone arrives")
    {
        auto garbage = gadget_bridge::ParseSetTime("setTime(1);E.setTimeZone(Simon);");
        auto empty = gadget_bridge::ParseSetTime("setTime(1);E.setTimeZone();");
        auto unterminated = gadget_bridge::ParseSetTime("setTime(1);E.setTimeZone(2.0");
        auto too_large = gadget_bridge::ParseSetTime("setTime(1);E.setTimeZone(15.0);");
        auto too_small = gadget_bridge::ParseSetTime("setTime(1);E.setTimeZone(-13.0);");

        THEN("the time is still used, but not the timezone")
        {
            for (const auto& time : {garbage, empty, unterminated, too_large, too_small})
            {
                REQUIRE(time);
                CHECK(time->utc == 1);
                CHECK(time->timezone_minutes == std::nullopt);
            }
        }
    }

    WHEN("broken time lines arrive")
    {
        THEN("they are ignored")
        {
            CHECK(gadget_bridge::ParseSetTime("") == std::nullopt);
            CHECK(gadget_bridge::ParseSetTime("setTime();") == std::nullopt);
            CHECK(gadget_bridge::ParseSetTime("setTime(Simon);") == std::nullopt);
            CHECK(gadget_bridge::ParseSetTime("setTime(-5);") == std::nullopt);
            CHECK(gadget_bridge::ParseSetTime("setTime(12.5);") == std::nullopt);
            CHECK(gadget_bridge::ParseSetTime("setTime(123") == std::nullopt);
            // Larger than uint32_t
            CHECK(gadget_bridge::ParseSetTime("setTime(4294967296);") == std::nullopt);
            CHECK(gadget_bridge::ParseSetTime("setTime(99999999999999999999);") ==
                  std::nullopt);
            // Only the timezone
            CHECK(gadget_bridge::ParseSetTime("E.setTimeZone(2.0);") == std::nullopt);
            CHECK(gadget_bridge::ParseSetTime("GB({\"t\":\"notify\"})") == std::nullopt);
        }
    }

    WHEN("the largest uint32_t time arrives")
    {
        auto time = gadget_bridge::ParseSetTime("setTime(4294967295);");

        THEN("it's parsed")
        {
            REQUIRE(time);
            CHECK(time->utc == 4294967295u);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "data is accepted on the UART characteristic")
{
    ble_pool.Start("ble");

    srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"notify\"})\n");
    DoRunLoop();
}

TEST_CASE_FIXTURE(Fixture, "the time from Gadgetbridge is forwarded")
{
    NullEventNotifier notifier;
    auto mailbox = post_office.Subscribe<MSG::network_time>(notifier);

    std::vector<MSG::network_time> times;
    auto collect = [&]() {
        mailbox->Collect().On<MSG::network_time>([&times](auto time) { times.push_back(*time); });
    };

    ble_pool.Start("ble");

    WHEN("the phone sends the time")
    {
        srv.Inject(kRxCharacteristicUuid, "\x10setTime(1729771234);E.setTimeZone(-3.5);\n");
        DoRunLoop();

        THEN("it is sent as a message")
        {
            collect();
            REQUIRE(times.size() == 1);
            CHECK(times[0].utc == 1729771234);
            CHECK(times[0].timezone_minutes == -210);
        }
    }

    WHEN("other JavaScript arrives")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10"
                   "Bangle.buzz();\n");
        DoRunLoop();

        THEN("no time is sent")
        {
            collect();
            CHECK(times.empty());
        }
    }
}

TEST_SUITE_END();
