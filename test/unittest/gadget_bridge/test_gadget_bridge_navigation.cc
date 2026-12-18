#include "gadget_bridge_fixture.hh"
#include "gadget_bridge_parse.hh"

TEST_SUITE_BEGIN("gadget_bridge_navigation");

TEST_CASE("gadgetbridge distances are converted to meters")
{
    WHEN("metric distances arrive")
    {
        THEN("they are converted")
        {
            CHECK(gadget_bridge::DistanceToMeters("300 m") == 300);
            CHECK(gadget_bridge::DistanceToMeters("0 m") == 0);
            CHECK(gadget_bridge::DistanceToMeters("1.4 km") == 1400);
            CHECK(gadget_bridge::DistanceToMeters("1,4 km") == 1400);
            CHECK(gadget_bridge::DistanceToMeters("12 km") == 12000);
            CHECK(gadget_bridge::DistanceToMeters("50m") == 50);
            CHECK(gadget_bridge::DistanceToMeters("2.5 KM") == 2500);
            CHECK(gadget_bridge::DistanceToMeters(".5 km") == 500);
        }
    }

    WHEN("imperial distances arrive")
    {
        THEN("they are converted and rounded")
        {
            CHECK(gadget_bridge::DistanceToMeters("500 ft") == 152);
            CHECK(gadget_bridge::DistanceToMeters("100 yd") == 91);
            CHECK(gadget_bridge::DistanceToMeters("0.2 mi") == 322);
            CHECK(gadget_bridge::DistanceToMeters("1 mi") == 1609);
        }
    }

    WHEN("other spaces are used")
    {
        THEN("they are accepted")
        {
            // No-break and narrow no-break space (UTF-8, after ParseLine)
            CHECK(gadget_bridge::DistanceToMeters("300\xc2\xa0m") == 300);
            CHECK(gadget_bridge::DistanceToMeters("1.4\xe2\x80\xafkm") == 1400);
            CHECK(gadget_bridge::DistanceToMeters("  300  m  ") == 300);
        }
    }

    WHEN("a plain number arrives")
    {
        THEN("it's meters")
        {
            CHECK(gadget_bridge::DistanceToMeters("75") == 75);
        }
    }

    WHEN("a full nav line arrives")
    {
        auto json = gadget_bridge::ParseLine(
            "GB({\"t\":\"nav\",\"distance\":\"1,2\xa0km\",\"action\":\"left\"})");

        THEN("the distance is converted after parsing")
        {
            REQUIRE(json);
            CHECK(gadget_bridge::DistanceToMeters(
                      json->Get<std::string>("distance").value_or("")) == 1200);
        }
    }

    WHEN("broken input arrives")
    {
        THEN("0 is returned")
        {
            CHECK(gadget_bridge::DistanceToMeters("") == 0);
            CHECK(gadget_bridge::DistanceToMeters(" ") == 0);
            CHECK(gadget_bridge::DistanceToMeters("m") == 0);
            CHECK(gadget_bridge::DistanceToMeters("km 300") == 0);
            CHECK(gadget_bridge::DistanceToMeters("-300 m") == 0);
            CHECK(gadget_bridge::DistanceToMeters("300 parsecs") == 0);
            CHECK(gadget_bridge::DistanceToMeters("300 mm") == 0);
            CHECK(gadget_bridge::DistanceToMeters("1.2.3 km") == 0);
            CHECK(gadget_bridge::DistanceToMeters("300 m extra") == 0);
            CHECK(gadget_bridge::DistanceToMeters("99999999999999999999 m") == 0);
            CHECK(gadget_bridge::DistanceToMeters(std::string_view("3\0 m", 4)) == 0);
        }
    }
}

TEST_CASE("gadgetbridge distances are rounded to avoid flicker")
{
    WHEN("the distance is below 100 m")
    {
        THEN("it's rounded to 5 m")
        {
            CHECK(gadget_bridge::RoundDistance(12) == 10);
            CHECK(gadget_bridge::RoundDistance(13) == 15);
            CHECK(gadget_bridge::RoundDistance(15) == 15);
            CHECK(gadget_bridge::RoundDistance(97) == 95);
            CHECK(gadget_bridge::RoundDistance(98) == 100);
        }
    }

    WHEN("the distance is 100 m or more")
    {
        THEN("it's rounded to 10 m")
        {
            CHECK(gadget_bridge::RoundDistance(100) == 100);
            CHECK(gadget_bridge::RoundDistance(104) == 100);
            CHECK(gadget_bridge::RoundDistance(105) == 110);
            CHECK(gadget_bridge::RoundDistance(152) == 150);
            CHECK(gadget_bridge::RoundDistance(1609) == 1610);
        }
    }

    WHEN("the distance is very short")
    {
        THEN("it's not rounded to 0, which means no navigation")
        {
            CHECK(gadget_bridge::RoundDistance(0) == 0);
            CHECK(gadget_bridge::RoundDistance(1) == 5);
            CHECK(gadget_bridge::RoundDistance(2) == 5);
            CHECK(gadget_bridge::RoundDistance(3) == 5);
        }
    }

    WHEN("the distance is huge")
    {
        THEN("it doesn't overflow")
        {
            CHECK(gadget_bridge::RoundDistance(std::numeric_limits<uint32_t>::max()) ==
                  4294967290);
            CHECK(gadget_bridge::RoundDistance(4294967284) == 4294967280);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "navigation from Gadgetbridge is forwarded")
{
    ble_pool.Start("ble");

    WHEN("a navigation instruction is received")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"nav\",\"action\":\"right\",\"distance\":\"160 m\","
                   "\"eta\":\"06:46\",\"instr\":\"Brittm\xe4ssgatan\"})\n");
        DoRunLoop();

        THEN("the navigation state is updated")
        {
            CHECK(state.Get<AS::navigation::active>() == true);
            CHECK(*state.Get<AS::navigation::next_street>() == "Brittmässgatan");
            CHECK(state.Get<AS::navigation::distance_to_next>() == 160);
            CHECK(state.Get<AS::navigation::turn_symbol>() == TurnSymbol::kTurnRight);
        }

        AND_WHEN("navigation ends")
        {
            srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"nav\"})\n");
            DoRunLoop();

            THEN("navigation is no longer active")
            {
                CHECK(state.Get<AS::navigation::active>() == false);
            }
        }

        AND_WHEN("no more instructions arrive for a while")
        {
            AdvanceTimeAndRunLoop(GadgetBridgeNavigation::kActiveTimeout - 1s);
            REQUIRE(state.Get<AS::navigation::active>() == true);

            AdvanceTimeAndRunLoop(2s);

            THEN("navigation is no longer active")
            {
                CHECK(state.Get<AS::navigation::active>() == false);
            }
        }

        AND_WHEN("the phone disconnects")
        {
            srv.SetConnected(true);
            RunLoopWhileReady();
            REQUIRE(state.Get<AS::navigation::active>() == true);

            srv.SetConnected(false);
            RunLoopWhileReady();

            THEN("navigation is no longer active, since the phone can't end it")
            {
                CHECK(state.Get<AS::navigation::active>() == false);
            }
        }
    }

    WHEN("a navigation instruction with broken field types is received")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"nav\",\"action\":7,\"distance\":null,\"eta\":[],"
                   "\"instr\":{\"a\":1}})\n");
        DoRunLoop();

        THEN("the broken fields are treated as empty")
        {
            CHECK(state.Get<AS::navigation::active>() == true);
            CHECK(*state.Get<AS::navigation::next_street>() == "");
            CHECK(state.Get<AS::navigation::distance_to_next>() == 0);
            CHECK(state.Get<AS::navigation::turn_symbol>() == TurnSymbol::kNone);
        }
    }
}

TEST_SUITE_END();
