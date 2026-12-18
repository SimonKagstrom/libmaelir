#include "ble_connection.hh"
#include "ble_server_stub.hh"
#include "gadget_bridge.hh"
#include "job_pool_thread.hh"
#include "json_writer.hh"
#include "line_collector.hh"
#include "mock_event_notifier.hh"
#include "test.hh"
#include "thread_fixture.hh"

#include <etl/base64_encoder.h>

namespace
{

// Sent on connect, after the battery status
constexpr auto kWeatherRequest = "{\"t\":\"weather\",\"v\":2,\"f\":false}\r\n";

// Sent on the first connect, after the weather request, with nothing stored yet
constexpr auto kCalendarSyncRequest = "{\"t\":\"force_calendar_sync\",\"ids\":[]}\r\n";

// Calendar colours as Java ints (Google Calendar "Tomato" and "Peacock")
constexpr int64_t kTomato = static_cast<int32_t>(0xffd50000);
constexpr int64_t kPeacock = static_cast<int32_t>(0xff039be5);

constexpr uint8_t kRed = 0b100;
constexpr uint8_t kCyan = 0b011;
constexpr uint8_t kBlue = 0b001;

constexpr uint32_t kHour = 60 * 60;

// A calendar event, like BangleJSDeviceSupport.onAddCalendarEvent
std::string
CalendarEventLine(
    int64_t id, uint32_t start, uint32_t duration, bool all_day = false, int64_t color = kTomato)
{
    return "\x10GB(" +
           JsonWriter()
               .Add("t", "calendar")
               .Add("id", id)
               .Add("type", 0)
               .Add("timestamp", start)
               .Add("durationInSeconds", duration)
               .Add("title", "Event " + std::to_string(id))
               .Add("description", "Bring the papers")
               .Add("location", "Kungsgatan 3")
               .Add("calName", "Personal")
               .Add("color", color)
               .Add("allDay", all_day)
               .ToString() +
           ")\n";
}

// The titles of the published events, in order
std::vector<std::string>
Titles(const Calendar& calendar)
{
    std::vector<std::string> out;
    for (const auto& event : calendar.events)
    {
        out.push_back(event.title);
    }

    return out;
}

// Builds version 2 weather data, like BangleJSDeviceSupport.handleWeatherV2
class WeatherV2Builder
{
public:
    // Also for negative (int8_t) values
    WeatherV2Builder& U8(int value)
    {
        data.push_back(static_cast<uint8_t>(value));
        return *this;
    }

    WeatherV2Builder& U16(uint16_t value)
    {
        U8(value & 0xff);
        return U8(value >> 8);
    }

    WeatherV2Builder& U32(uint32_t value)
    {
        U16(value & 0xffff);
        return U16(value >> 16);
    }

    // -3 °C, light rain etc.
    WeatherV2Builder& Current()
    {
        return U8(-3)        // Temperature
            .U8(2)           // High
            .U8(-5)          // Low
            .U8(81)          // Humidity
            .U8(40)          // Rain probability
            .U8(36)          // UV index 3.6
            .U8(96)          // Rain (500)
            .U16(1260)       // Wind 12.6 km/h
            .U16(225)        // Wind direction
            .U8(-6)          // Dew point
            .U16(10132)      // Pressure 1013.2 hPa
            .U8(75)          // Cloud cover
            .U32(100000)     // Visibility 10 km
            .U32(1765008000) // Sunrise
            .U32(1765031000) // Sunset
            .U32(1765020000) // Moon rise
            .U32(1765060000) // Moon set
            .U16(180)        // Moon phase
            .U8(-8);         // Feels like
    }

    // As Android Base64.DEFAULT, i.e., with a newline every 76 characters and at the end
    std::string ToBase64() const
    {
        etl::base64_rfc4648_padding_encoder<1024> encoder;
        REQUIRE(encoder.encode_final(data.begin(), data.end()));

        std::string out;
        for (auto i = 0u; i < encoder.size(); i++)
        {
            out += encoder.begin()[i];
            if (i % 76 == 75)
            {
                out += '\n';
            }
        }

        return out + '\n';
    }

    // A complete line from Gadgetbridge, with the newlines escaped
    std::string ToLine() const
    {
        std::string escaped;
        for (auto c : ToBase64())
        {
            escaped += c == '\n' ? std::string("\\n") : std::string(1, c);
        }

        return "\x10GB({\"t\":\"weather\",\"v\":2,\"l\":\"G\xf6teborg\",\"c\":\"light "
               "rain\",\"d\":\"" +
               escaped + "\"})\n";
    }

    std::vector<uint8_t> data;
};

class Fixture : public ThreadFixture
{
public:
    Fixture()
    {
        // Like on target: the connection first, since it starts the server
        ble_pool.AttachPooledThread(std::make_unique<BleConnection>(srv, state));
        ble_pool.AttachPooledThread(std::make_unique<GadgetBridge>(srv, state, post_office));
        SetThread(&ble_pool);
    }

    BleServerStub srv;
    ApplicationState state;
    PostOffice<MSG::AllMessages> post_office;

    JobPoolThread ble_pool;
};

} // namespace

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
        auto json = GadgetBridgeProtocol::ParseLine(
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
        auto json = GadgetBridgeProtocol::ParseLine("\x10GB({\"t\":\"nav\",\"instr\":\"towards "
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
            REQUIRE(GadgetBridgeProtocol::ParseLine("\x10setTime(1234);E.setTimeZone(2.0);") ==
                    std::nullopt);
            REQUIRE(GadgetBridgeProtocol::ParseLine("GB({broken)") == std::nullopt);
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
        auto time = GadgetBridgeProtocol::ParseSetTime(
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
        auto india = GadgetBridgeProtocol::ParseSetTime("setTime(1);E.setTimeZone(5.5);");
        auto nepal = GadgetBridgeProtocol::ParseSetTime("setTime(1);E.setTimeZone(5.75);");
        auto newfoundland = GadgetBridgeProtocol::ParseSetTime("setTime(1);E.setTimeZone(-3.5);");
        auto utc = GadgetBridgeProtocol::ParseSetTime("setTime(1);E.setTimeZone(0.0);");
        auto integer = GadgetBridgeProtocol::ParseSetTime("setTime(1);E.setTimeZone(-8);");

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
        auto time = GadgetBridgeProtocol::ParseSetTime("\x10setTime(1729771234);");

        THEN("only the time is parsed")
        {
            REQUIRE(time);
            CHECK(time->utc == 1729771234);
            CHECK(time->timezone_minutes == std::nullopt);
        }
    }

    WHEN("a time line with a broken timezone arrives")
    {
        auto garbage = GadgetBridgeProtocol::ParseSetTime("setTime(1);E.setTimeZone(Simon);");
        auto empty = GadgetBridgeProtocol::ParseSetTime("setTime(1);E.setTimeZone();");
        auto unterminated = GadgetBridgeProtocol::ParseSetTime("setTime(1);E.setTimeZone(2.0");
        auto too_large = GadgetBridgeProtocol::ParseSetTime("setTime(1);E.setTimeZone(15.0);");
        auto too_small = GadgetBridgeProtocol::ParseSetTime("setTime(1);E.setTimeZone(-13.0);");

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
            CHECK(GadgetBridgeProtocol::ParseSetTime("") == std::nullopt);
            CHECK(GadgetBridgeProtocol::ParseSetTime("setTime();") == std::nullopt);
            CHECK(GadgetBridgeProtocol::ParseSetTime("setTime(Simon);") == std::nullopt);
            CHECK(GadgetBridgeProtocol::ParseSetTime("setTime(-5);") == std::nullopt);
            CHECK(GadgetBridgeProtocol::ParseSetTime("setTime(12.5);") == std::nullopt);
            CHECK(GadgetBridgeProtocol::ParseSetTime("setTime(123") == std::nullopt);
            // Larger than uint32_t
            CHECK(GadgetBridgeProtocol::ParseSetTime("setTime(4294967296);") == std::nullopt);
            CHECK(GadgetBridgeProtocol::ParseSetTime("setTime(99999999999999999999);") ==
                  std::nullopt);
            // Only the timezone
            CHECK(GadgetBridgeProtocol::ParseSetTime("E.setTimeZone(2.0);") == std::nullopt);
            CHECK(GadgetBridgeProtocol::ParseSetTime("GB({\"t\":\"notify\"})") == std::nullopt);
        }
    }

    WHEN("the largest uint32_t time arrives")
    {
        auto time = GadgetBridgeProtocol::ParseSetTime("setTime(4294967295);");

        THEN("it's parsed")
        {
            REQUIRE(time);
            CHECK(time->utc == 4294967295u);
        }
    }
}

TEST_CASE("gadgetbridge distances are converted to meters")
{
    WHEN("metric distances arrive")
    {
        THEN("they are converted")
        {
            CHECK(GadgetBridgeProtocol::DistanceToMeters("300 m") == 300);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("0 m") == 0);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("1.4 km") == 1400);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("1,4 km") == 1400);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("12 km") == 12000);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("50m") == 50);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("2.5 KM") == 2500);
            CHECK(GadgetBridgeProtocol::DistanceToMeters(".5 km") == 500);
        }
    }

    WHEN("imperial distances arrive")
    {
        THEN("they are converted and rounded")
        {
            CHECK(GadgetBridgeProtocol::DistanceToMeters("500 ft") == 152);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("100 yd") == 91);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("0.2 mi") == 322);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("1 mi") == 1609);
        }
    }

    WHEN("other spaces are used")
    {
        THEN("they are accepted")
        {
            // No-break and narrow no-break space (UTF-8, after ParseLine)
            CHECK(GadgetBridgeProtocol::DistanceToMeters("300\xc2\xa0m") == 300);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("1.4\xe2\x80\xafkm") == 1400);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("  300  m  ") == 300);
        }
    }

    WHEN("a plain number arrives")
    {
        THEN("it's meters")
        {
            CHECK(GadgetBridgeProtocol::DistanceToMeters("75") == 75);
        }
    }

    WHEN("a full nav line arrives")
    {
        auto json = GadgetBridgeProtocol::ParseLine(
            "GB({\"t\":\"nav\",\"distance\":\"1,2\xa0km\",\"action\":\"left\"})");

        THEN("the distance is converted after parsing")
        {
            REQUIRE(json);
            CHECK(GadgetBridgeProtocol::DistanceToMeters(
                      json->Get<std::string>("distance").value_or("")) == 1200);
        }
    }

    WHEN("broken input arrives")
    {
        THEN("0 is returned")
        {
            CHECK(GadgetBridgeProtocol::DistanceToMeters("") == 0);
            CHECK(GadgetBridgeProtocol::DistanceToMeters(" ") == 0);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("m") == 0);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("km 300") == 0);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("-300 m") == 0);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("300 parsecs") == 0);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("300 mm") == 0);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("1.2.3 km") == 0);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("300 m extra") == 0);
            CHECK(GadgetBridgeProtocol::DistanceToMeters("99999999999999999999 m") == 0);
            CHECK(GadgetBridgeProtocol::DistanceToMeters(std::string_view("3\0 m", 4)) == 0);
        }
    }
}

TEST_CASE("gadgetbridge distances are rounded to avoid flicker")
{
    WHEN("the distance is below 100 m")
    {
        THEN("it's rounded to 5 m")
        {
            CHECK(GadgetBridgeProtocol::RoundDistance(12) == 10);
            CHECK(GadgetBridgeProtocol::RoundDistance(13) == 15);
            CHECK(GadgetBridgeProtocol::RoundDistance(15) == 15);
            CHECK(GadgetBridgeProtocol::RoundDistance(97) == 95);
            CHECK(GadgetBridgeProtocol::RoundDistance(98) == 100);
        }
    }

    WHEN("the distance is 100 m or more")
    {
        THEN("it's rounded to 10 m")
        {
            CHECK(GadgetBridgeProtocol::RoundDistance(100) == 100);
            CHECK(GadgetBridgeProtocol::RoundDistance(104) == 100);
            CHECK(GadgetBridgeProtocol::RoundDistance(105) == 110);
            CHECK(GadgetBridgeProtocol::RoundDistance(152) == 150);
            CHECK(GadgetBridgeProtocol::RoundDistance(1609) == 1610);
        }
    }

    WHEN("the distance is very short")
    {
        THEN("it's not rounded to 0, which means no navigation")
        {
            CHECK(GadgetBridgeProtocol::RoundDistance(0) == 0);
            CHECK(GadgetBridgeProtocol::RoundDistance(1) == 5);
            CHECK(GadgetBridgeProtocol::RoundDistance(2) == 5);
            CHECK(GadgetBridgeProtocol::RoundDistance(3) == 5);
        }
    }

    WHEN("the distance is huge")
    {
        THEN("it doesn't overflow")
        {
            CHECK(GadgetBridgeProtocol::RoundDistance(std::numeric_limits<uint32_t>::max()) ==
                  4294967290);
            CHECK(GadgetBridgeProtocol::RoundDistance(4294967284) == 4294967280);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "data is accepted on the UART characteristic")
{
    ble_pool.Start("ble");

    srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"notify\"})\n");
    DoRunLoop();
}

TEST_CASE_FIXTURE(Fixture, "GPS status requests from Gadgetbridge are replied to")
{
    ble_pool.Start("ble");

    srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"is_gps_active\"})\n");
    DoRunLoop();

    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);
    REQUIRE(srv.notified[tx[0]] == "{\"t\":\"gps_power\",\"status\":false}\r\n");
}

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
            AdvanceTimeAndRunLoop(GadgetBridgeProtocol::kCallTimeout - 1s);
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
            AdvanceTimeAndRunLoop(59s);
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
            CHECK(srv.notified[tx[0]] == std::string("{\"t\":\"status\",\"bat\":0,\"chg\":0}\r\n") +
                                             kWeatherRequest);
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
            post_office.Send<MSG::send_steps>({42});
            DoRunLoop();

            THEN("they are sent as an activity sample")
            {
                CHECK(srv.notified[tx[0]] == "{\"t\":\"act\",\"stp\":42}\r\n");
            }

            AND_WHEN("more steps are reported")
            {
                srv.notified[tx[0]].clear();
                post_office.Send<MSG::send_steps>({7});
                DoRunLoop();

                THEN("only the new steps are sent")
                {
                    CHECK(srv.notified[tx[0]] == "{\"t\":\"act\",\"stp\":7}\r\n");
                }
            }
        }

        AND_WHEN("zero steps are reported")
        {
            post_office.Send<MSG::send_steps>({0});
            DoRunLoop();

            THEN("an activity sample is still sent")
            {
                CHECK(srv.notified[tx[0]] == "{\"t\":\"act\",\"stp\":0}\r\n");
            }
        }
    }

    WHEN("steps are reported while disconnected")
    {
        post_office.Send<MSG::send_steps>({10});
        DoRunLoop();
        post_office.Send<MSG::send_steps>({5});
        DoRunLoop();

        THEN("nothing is sent")
        {
            CHECK(srv.notified[tx[0]] == "");
        }

        AND_WHEN("the phone connects")
        {
            state.Set<AS::bluetooth::connected>(true);
            DoRunLoop();

            THEN("the sum is sent after the status and requests")
            {
                CHECK(srv.notified[tx[0]] ==
                      std::string("{\"t\":\"status\",\"bat\":0,\"chg\":0}\r\n") + kWeatherRequest +
                          "{\"t\":\"act\",\"stp\":15}\r\n");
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

    WHEN("the phone connects without unsent steps")
    {
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();

        THEN("no activity sample is sent")
        {
            CHECK(srv.notified[tx[0]] == std::string("{\"t\":\"status\",\"bat\":0,\"chg\":0}\r\n") +
                                             kWeatherRequest);
        }
    }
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

TEST_CASE("weather condition codes are simplified")
{
    using P = GadgetBridgeProtocol;

    WHEN("OpenWeatherMap codes arrive")
    {
        THEN("they are grouped")
        {
            CHECK(P::OwmCodeToCondition(211) == WeatherCondition::kThunderstorm);
            CHECK(P::OwmCodeToCondition(301) == WeatherCondition::kDrizzle);
            CHECK(P::OwmCodeToCondition(500) == WeatherCondition::kRain);
            CHECK(P::OwmCodeToCondition(504) == WeatherCondition::kRain);
            CHECK(P::OwmCodeToCondition(511) == WeatherCondition::kSleet);
            CHECK(P::OwmCodeToCondition(520) == WeatherCondition::kShowers);
            CHECK(P::OwmCodeToCondition(531) == WeatherCondition::kShowers);
            CHECK(P::OwmCodeToCondition(600) == WeatherCondition::kSnow);
            CHECK(P::OwmCodeToCondition(611) == WeatherCondition::kSleet);
            CHECK(P::OwmCodeToCondition(616) == WeatherCondition::kSleet);
            CHECK(P::OwmCodeToCondition(622) == WeatherCondition::kSnow);
            CHECK(P::OwmCodeToCondition(741) == WeatherCondition::kFog);
            CHECK(P::OwmCodeToCondition(771) == WeatherCondition::kWindy);
            CHECK(P::OwmCodeToCondition(781) == WeatherCondition::kWindy);
            CHECK(P::OwmCodeToCondition(800) == WeatherCondition::kClear);
            CHECK(P::OwmCodeToCondition(801) == WeatherCondition::kFewClouds);
            CHECK(P::OwmCodeToCondition(802) == WeatherCondition::kCloudy);
            CHECK(P::OwmCodeToCondition(803) == WeatherCondition::kCloudy);
            CHECK(P::OwmCodeToCondition(804) == WeatherCondition::kOvercast);
        }
    }

    WHEN("unknown OpenWeatherMap codes arrive")
    {
        THEN("they are unknown")
        {
            CHECK(P::OwmCodeToCondition(0) == WeatherCondition::kUnknown);
            CHECK(P::OwmCodeToCondition(199) == WeatherCondition::kUnknown);
            CHECK(P::OwmCodeToCondition(400) == WeatherCondition::kUnknown);
            CHECK(P::OwmCodeToCondition(805) == WeatherCondition::kUnknown);
            CHECK(P::OwmCodeToCondition(900) == WeatherCondition::kUnknown);
            CHECK(P::OwmCodeToCondition(0xffffffff) == WeatherCondition::kUnknown);
        }
    }

    WHEN("Gadgetbridge codes arrive")
    {
        THEN("they are mapped through the OpenWeatherMap code")
        {
            CHECK(P::GadgetbridgeCodeToCondition(0) == WeatherCondition::kThunderstorm);
            CHECK(P::GadgetbridgeCodeToCondition(9) == WeatherCondition::kThunderstorm);
            CHECK(P::GadgetbridgeCodeToCondition(32) == WeatherCondition::kDrizzle);
            CHECK(P::GadgetbridgeCodeToCondition(96) == WeatherCondition::kRain);
            CHECK(P::GadgetbridgeCodeToCondition(101) == WeatherCondition::kSleet);   // 511
            CHECK(P::GadgetbridgeCodeToCondition(102) == WeatherCondition::kShowers); // 520
            CHECK(P::GadgetbridgeCodeToCondition(128) == WeatherCondition::kSnow);
            CHECK(P::GadgetbridgeCodeToCondition(131) == WeatherCondition::kSleet); // 611
            CHECK(P::GadgetbridgeCodeToCondition(160) == WeatherCondition::kFog);
            CHECK(P::GadgetbridgeCodeToCondition(168) == WeatherCondition::kWindy); // 771
            CHECK(P::GadgetbridgeCodeToCondition(192) == WeatherCondition::kClear);
            CHECK(P::GadgetbridgeCodeToCondition(193) == WeatherCondition::kFewClouds);
            CHECK(P::GadgetbridgeCodeToCondition(196) == WeatherCondition::kOvercast);
        }
    }

    WHEN("unknown Gadgetbridge codes arrive")
    {
        THEN("they are unknown")
        {
            // Past the end of a group, or index -1 (the end of the previous group)
            CHECK(P::GadgetbridgeCodeToCondition(10) == WeatherCondition::kUnknown);
            CHECK(P::GadgetbridgeCodeToCondition(31) == WeatherCondition::kUnknown);
            CHECK(P::GadgetbridgeCodeToCondition(63) == WeatherCondition::kUnknown);
            CHECK(P::GadgetbridgeCodeToCondition(64) == WeatherCondition::kUnknown);
            CHECK(P::GadgetbridgeCodeToCondition(197) == WeatherCondition::kUnknown);
            CHECK(P::GadgetbridgeCodeToCondition(224) == WeatherCondition::kUnknown);
            CHECK(P::GadgetbridgeCodeToCondition(255) == WeatherCondition::kUnknown);
        }
    }
}

TEST_CASE("version 2 weather data is decoded")
{
    WeatherV2Builder builder;
    builder.Current();

    WHEN("the current weather arrives, without forecasts")
    {
        auto decoded = GadgetBridgeProtocol::DecodeWeatherV2(builder.ToBase64());
        REQUIRE(decoded);
        const auto& weather = *decoded;

        THEN("it's decoded and rounded")
        {
            CHECK(weather.temperature == -3);
            CHECK(weather.temperature_high == 2);
            CHECK(weather.temperature_low == -5);
            CHECK(weather.humidity == 81);
            CHECK(weather.rain_probability == 40);
            CHECK(weather.uv_index == 4);
            CHECK(weather.condition == WeatherCondition::kRain);
            CHECK(weather.wind_speed == 13);
            CHECK(weather.wind_direction == 225);
            CHECK(weather.sunrise == 1765008000);
            CHECK(weather.sunset == 1765031000);
            CHECK(weather.feels_like == -8);
        }
        AND_THEN("the rest is left for the caller")
        {
            CHECK(weather.valid == false);
            CHECK(weather.location == "");
        }
    }

    WHEN("the largest forecasts arrive as well")
    {
        // As many as Gadgetbridge sends: hours with a timestamp, days, 6 fields each
        constexpr auto kHours = 25;
        constexpr auto kDays = 7;

        builder.U8(kHours).U32(1765011600);
        for (auto i = 0; i < kHours * 6; i++)
        {
            builder.U8(i % kHours);
        }
        builder.U8(kDays);
        for (auto i = 0; i < kDays * 6; i++)
        {
            builder.U8(i % kDays);
        }
        // Data Gadgetbridge might add in the future
        builder.U8(1).U8(2);

        THEN("they are ignored, and the current weather decoded")
        {
            auto decoded = GadgetBridgeProtocol::DecodeWeatherV2(builder.ToBase64());
            REQUIRE(decoded);
            CHECK(decoded->temperature == -3);
            CHECK(decoded->feels_like == -8);
        }
    }

    WHEN("truncated forecasts arrive")
    {
        builder.U8(2).U32(1765011600).U8(0).U8(15).U8(-4);

        THEN("they are ignored as well")
        {
            auto decoded = GadgetBridgeProtocol::DecodeWeatherV2(builder.ToBase64());
            REQUIRE(decoded);
            CHECK(decoded->temperature == -3);
        }
    }

    WHEN("the data is without line breaks")
    {
        auto base64 = builder.ToBase64();
        std::erase(base64, '\n');

        THEN("it's decoded as well")
        {
            auto decoded = GadgetBridgeProtocol::DecodeWeatherV2(base64);
            REQUIRE(decoded);
            CHECK(decoded->temperature == -3);
        }
    }

    WHEN("the current weather is truncated")
    {
        builder.data.pop_back();

        THEN("it's rejected")
        {
            CHECK(GadgetBridgeProtocol::DecodeWeatherV2(builder.ToBase64()) == std::nullopt);
        }
    }

    WHEN("forecasts larger than Gadgetbridge sends arrive")
    {
        constexpr auto kTooMany = 40;

        WeatherV2Builder hourly = builder;
        hourly.U8(kTooMany).U32(1765011600);
        for (auto i = 0; i < kTooMany * 6 + 1; i++)
        {
            hourly.U8(0);
        }

        WeatherV2Builder daily = builder;
        daily.U8(0).U8(kTooMany);
        for (auto i = 0; i < kTooMany * 6; i++)
        {
            daily.U8(0);
        }

        THEN("they don't fit the decode buffer, and are rejected")
        {
            CHECK(GadgetBridgeProtocol::DecodeWeatherV2(hourly.ToBase64()) == std::nullopt);
            CHECK(GadgetBridgeProtocol::DecodeWeatherV2(daily.ToBase64()) == std::nullopt);
        }
    }

    WHEN("broken base64 arrives")
    {
        auto base64 = builder.ToBase64();

        THEN("it's rejected")
        {
            CHECK(GadgetBridgeProtocol::DecodeWeatherV2("") == std::nullopt);
            CHECK(GadgetBridgeProtocol::DecodeWeatherV2("\n") == std::nullopt);
            CHECK(GadgetBridgeProtocol::DecodeWeatherV2("Simon!") == std::nullopt);
            CHECK(GadgetBridgeProtocol::DecodeWeatherV2("atob(\"" + base64 + "\")") ==
                  std::nullopt);
            CHECK(GadgetBridgeProtocol::DecodeWeatherV2(base64 + "=AAAA") == std::nullopt);
            CHECK(GadgetBridgeProtocol::DecodeWeatherV2(base64.substr(0, 10)) == std::nullopt);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "weather from Gadgetbridge is stored")
{
    ble_pool.Start("ble");
    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);

    state.Set<AS::clock>(1765000000);

    REQUIRE(state.Get<AS::weather>()->valid == false);

    WHEN("version 1 weather arrives")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"weather\",\"v\":1,\"temp\":283,\"hi\":285,\"lo\":263,"
                   "\"hum\":81,\"rain\":40,\"uv\":1,\"code\":521,\"txt\":\"shower rain\","
                   "\"wind\":12.6,\"wdir\":225,\"loc\":\"G\xf6teborg\"})\n");
        DoRunLoop();

        THEN("it's stored, in °C")
        {
            auto weather = state.Get<AS::weather>();
            CHECK(weather->valid == true);
            CHECK(weather->updated == 1765000000);
            CHECK(weather->location == "Göteborg");
            CHECK(weather->description == "shower rain");
            CHECK(weather->condition == WeatherCondition::kShowers);
            CHECK(weather->temperature == 10);
            CHECK(weather->temperature_high == 12);
            CHECK(weather->temperature_low == -10);
            CHECK(weather->humidity == 81);
            CHECK(weather->rain_probability == 40);
            CHECK(weather->uv_index == 1);
            CHECK(weather->wind_speed == 13);
            CHECK(weather->wind_direction == 225);
        }
        AND_THEN("version 2 is requested, for the details")
        {
            CHECK(srv.notified[tx[0]] == kWeatherRequest);
        }
    }

    WHEN("version 2 weather arrives, with forecasts")
    {
        // 13 hours and one day, which are ignored
        WeatherV2Builder builder;
        builder.Current().U8(13).U32(1765000800);
        for (auto i = 0; i < 13 * 6; i++)
        {
            builder.U8(i % 13);
        }
        builder.U8(1).U8(3).U8(-6).U8(193).U8(8).U8(0).U8(10);

        srv.Inject(kRxCharacteristicUuid, builder.ToLine());
        DoRunLoop();

        THEN("it's stored")
        {
            auto weather = state.Get<AS::weather>();
            CHECK(weather->valid == true);
            CHECK(weather->updated == 1765000000);
            CHECK(weather->location == "Göteborg");
            CHECK(weather->description == "light rain");
            CHECK(weather->temperature == -3);
            CHECK(weather->sunrise == 1765008000);
        }
        AND_THEN("nothing is requested")
        {
            CHECK(srv.notified[tx[0]] == "");
        }

        AND_WHEN("version 1 weather arrives later")
        {
            state.Set<AS::clock>(1765003600);
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"weather\",\"v\":1,\"temp\":275,\"code\":800,"
                       "\"txt\":\"clear sky\",\"loc\":\"Lerum\"})\n");
            DoRunLoop();

            THEN("the current weather is replaced")
            {
                auto weather = state.Get<AS::weather>();
                CHECK(weather->updated == 1765003600);
                CHECK(weather->location == "Lerum");
                CHECK(weather->condition == WeatherCondition::kClear);
                CHECK(weather->temperature == 2);
            }
            AND_THEN("missing fields are zero")
            {
                auto weather = state.Get<AS::weather>();
                CHECK(weather->temperature_high == 0);
                CHECK(weather->humidity == 0);
                CHECK(weather->wind_speed == 0);
            }
            AND_THEN("the details are kept until requested again")
            {
                auto weather = state.Get<AS::weather>();
                CHECK(weather->sunrise == 1765008000);
                CHECK(weather->feels_like == -8);
                CHECK(srv.notified[tx[0]] == kWeatherRequest);
            }
        }

        AND_WHEN("broken weather arrives")
        {
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"weather\",\"v\":2,\"l\":\"Lerum\",\"d\":\"Simon\"})\n");
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"weather\",\"v\":2,\"l\":\"Lerum\"})\n");
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"weather\",\"v\":3,\"temp\":275,\"loc\":\"Lerum\"})\n");
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"weather\",\"v\":1,\"loc\":\"Lerum\"})\n");
            srv.Inject(kRxCharacteristicUuid,
                       "\x10GB({\"t\":\"weather\",\"v\":\"Simon\",\"temp\":\"Simon\"})\n");
            DoRunLoop();

            THEN("the last weather is kept")
            {
                auto weather = state.Get<AS::weather>();
                CHECK(weather->location == "Göteborg");
                CHECK(weather->temperature == -3);
                CHECK(srv.notified[tx[0]] == "");
            }
        }
    }

    WHEN("version 1 weather without a version and with broken fields arrives")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"weather\",\"temp\":100000,\"hi\":0,\"lo\":\"cold\","
                   "\"hum\":300,\"rain\":-5,\"code\":-1,\"wind\":-3.5,\"wdir\":null})\n");
        DoRunLoop();

        THEN("it's clamped, and broken fields are zero")
        {
            auto weather = state.Get<AS::weather>();
            CHECK(weather->valid == true);
            CHECK(weather->temperature == 127);
            CHECK(weather->temperature_high == -128);
            CHECK(weather->temperature_low == 0);
            CHECK(weather->humidity == 255);
            CHECK(weather->rain_probability == 0);
            CHECK(weather->condition == WeatherCondition::kUnknown);
            CHECK(weather->wind_speed == 0);
            CHECK(weather->wind_direction == 0);
            CHECK(weather->location == "");
        }
    }

    WHEN("the phone connects")
    {
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();

        THEN("the weather is requested")
        {
            CHECK(srv.notified[tx[0]].contains(kWeatherRequest));
        }
    }
}

TEST_CASE("calendar colours are simplified to the nearest hue")
{
    // The six themselves
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xffff0000) == 0b100);
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xff00ff00) == 0b010);
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xff0000ff) == 0b001);
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xffffff00) == 0b110);
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xff00ffff) == 0b011);
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xffff00ff) == 0b101);

    // Google Calendar colours: Tomato, Basil, Peacock, Grape, Banana
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xffd50000) == 0b100);
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xff0b8043) == 0b010);
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xff039be5) == 0b011);
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xff8e24aa) == 0b101);
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xfff6bf26) == 0b110);

    // Orange is just past the middle, between red and yellow
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xffff7f00) == 0b100);
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xffff8000) == 0b110);

    // Dark and pale colours keep their hue, rather than becoming black or white
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xff200000) == 0b100);
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xffffe0e0) == 0b100);
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0xffe0e0ff) == 0b001);

    // The alpha is ignored
    CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(0x00ff0000) == 0b100);

    // Greys have no hue
    for (auto grey : {0xff000000u, 0xffffffffu, 0xff616161u, 0u})
    {
        CAPTURE(grey);
        CHECK(GadgetBridgeProtocol::ArgbToCalendarColor(grey) == kBlue);
    }
}

TEST_CASE_FIXTURE(Fixture, "calendar events from Gadgetbridge are published")
{
    // 2025-12-06 05:46:40 UTC
    constexpr uint32_t kNow = 1765000000;

    ble_pool.Start("ble");
    state.Set<AS::clock>(kNow);
    state.Set<AS::timezone>(60);
    DoRunLoop();

    REQUIRE(state.Get<AS::calendar>()->events.empty());
    REQUIRE(state.Get<AS::calendar>()->updated == 0);

    WHEN("events arrive, out of order")
    {
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(3, kNow + 3 * kHour, kHour));
        srv.Inject(kRxCharacteristicUuid,
                   CalendarEventLine(1, kNow + kHour, kHour / 2, false, kPeacock));
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(2, kNow + 2 * kHour, kHour));
        DoRunLoop();

        THEN("they are published by start")
        {
            auto calendar = state.Get<AS::calendar>();
            CHECK(calendar->updated == kNow);
            REQUIRE(Titles(*calendar) ==
                    std::vector<std::string> {"Event 1", "Event 2", "Event 3"});

            CHECK(calendar->events[0].start == kNow + kHour);
            CHECK(calendar->events[0].duration == kHour / 2);
            CHECK(calendar->events[0].color == kCyan);
            CHECK(calendar->events[1].color == kRed);
            CHECK_FALSE(calendar->events[0].IsAllDay(60));
        }

        AND_WHEN("an event is changed")
        {
            srv.Inject(kRxCharacteristicUuid, CalendarEventLine(1, kNow + 4 * kHour, kHour));
            DoRunLoop();

            THEN("it's replaced")
            {
                auto calendar = state.Get<AS::calendar>();
                REQUIRE(Titles(*calendar) ==
                        std::vector<std::string> {"Event 2", "Event 3", "Event 1"});
                CHECK(calendar->events[2].start == kNow + 4 * kHour);
                CHECK(calendar->events[2].color == kRed);
            }
        }

        AND_WHEN("an event is removed")
        {
            srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"calendar-\",\"id\":2})\n");
            DoRunLoop();

            THEN("it's no longer published")
            {
                CHECK(Titles(*state.Get<AS::calendar>()) ==
                      std::vector<std::string> {"Event 1", "Event 3"});
            }
        }

        AND_WHEN("several events, and an unknown one, are removed at once")
        {
            srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"calendar-\",\"id\":[1,3,17]})\n");
            DoRunLoop();

            THEN("they are no longer published")
            {
                CHECK(Titles(*state.Get<AS::calendar>()) == std::vector<std::string> {"Event 2"});
            }
        }

        AND_WHEN("time passes the end of the first event")
        {
            // As the clock handler, at the minute boundary
            state.Set<AS::clock>(kNow + kHour + kHour / 2);
            AdvanceTimeAndRunLoop(seconds(kHour + kHour / 2));
            auto before = Titles(*state.Get<AS::calendar>());

            AdvanceTimeAndRunLoop(GadgetBridgeProtocol::kCalendarEndMargin);

            THEN("it's removed after the margin, but not before")
            {
                CHECK(before == std::vector<std::string> {"Event 1", "Event 2", "Event 3"});

                auto calendar = state.Get<AS::calendar>();
                CHECK(Titles(*calendar) == std::vector<std::string> {"Event 2", "Event 3"});
                CHECK(calendar->updated == kNow);
            }
        }

        AND_WHEN("the clock is late when the first event ends")
        {
            state.Set<AS::clock>(kNow + kHour + kHour / 2 - 60);
            AdvanceTimeAndRunLoop(seconds(kHour + kHour / 2) +
                                  GadgetBridgeProtocol::kCalendarEndMargin);
            auto before = Titles(*state.Get<AS::calendar>());

            // The timer is restarted, for what's left according to the clock
            state.Set<AS::clock>(kNow + kHour + kHour / 2);
            AdvanceTimeAndRunLoop(60s + GadgetBridgeProtocol::kCalendarEndMargin);

            THEN("it's removed when the clock has passed it")
            {
                CHECK(before == std::vector<std::string> {"Event 1", "Event 2", "Event 3"});
                CHECK(Titles(*state.Get<AS::calendar>()) ==
                      std::vector<std::string> {"Event 2", "Event 3"});
            }
        }

        AND_WHEN("only the clock changes")
        {
            state.Set<AS::clock>(kNow + 10 * kHour);
            DoRunLoop();

            THEN("nothing is removed until the next end")
            {
                CHECK(state.Get<AS::calendar>()->events.size() == 3);
            }
        }
    }

    WHEN("an event ending in more than a day arrives")
    {
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(1, kNow - kHour, 3 * 24 * kHour));
        DoRunLoop();

        AND_WHEN("time passes its end")
        {
            state.Set<AS::clock>(kNow + 2 * 24 * kHour - kHour - 60);
            AdvanceTimeAndRunLoop(seconds(2 * 24 * kHour - kHour - 60));
            auto before = Titles(*state.Get<AS::calendar>());

            state.Set<AS::clock>(kNow + 3 * 24 * kHour - kHour);
            AdvanceTimeAndRunLoop(seconds(24 * kHour + 60) +
                                  GadgetBridgeProtocol::kCalendarEndMargin);

            THEN("it's removed then, but not before")
            {
                CHECK(before == std::vector<std::string> {"Event 1"});
                CHECK(state.Get<AS::calendar>()->events.empty());
            }
        }
    }

    WHEN("an ended and an ongoing event arrive")
    {
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(1, kNow - 2 * kHour, kHour));
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(2, kNow - kHour, 2 * kHour));
        DoRunLoop();

        THEN("only the ongoing one is published")
        {
            CHECK(Titles(*state.Get<AS::calendar>()) == std::vector<std::string> {"Event 2"});
        }
    }

    WHEN("broken events arrive")
    {
        for (const auto& line : {
                 "{\"t\":\"calendar\",\"timestamp\":1765003600}",
                 "{\"t\":\"calendar\",\"id\":1}",
                 "{\"t\":\"calendar\",\"id\":2,\"timestamp\":\"1765003600\"}",
                 "{\"t\":\"calendar\",\"id\":3,\"timestamp\":-1}",
                 "{\"t\":\"calendar\",\"id\":\"4\",\"timestamp\":1765003600}",
                 "{\"t\":\"calendar-\"}",
                 "{\"t\":\"calendar-\",\"id\":\"4\"}",
             })
        {
            srv.Inject(kRxCharacteristicUuid, std::string("\x10GB(") + line + ")\n");
        }
        DoRunLoop();

        THEN("they are ignored")
        {
            CHECK(state.Get<AS::calendar>()->events.empty());
            CHECK(state.Get<AS::calendar>()->updated == 0);
        }
    }

    WHEN("an event with only an id and start arrives")
    {
        srv.Inject(kRxCharacteristicUuid,
                   "\x10GB({\"t\":\"calendar\",\"id\":5,\"timestamp\":1765003600,"
                   "\"durationInSeconds\":-1,\"color\":\"red\",\"allDay\":1})\n");
        DoRunLoop();

        THEN("the rest is empty")
        {
            auto calendar = state.Get<AS::calendar>();
            REQUIRE(calendar->events.size() == 1);
            CHECK(calendar->events[0].title == "");
            CHECK(calendar->events[0].start == 1765003600);
            CHECK(calendar->events[0].duration == 0);
            CHECK(calendar->events[0].color == kBlue);
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "all-day calendar events start at local midnight")
{
    // 2025-12-06 05:46:40 UTC, and the UTC midnights around it
    constexpr uint32_t kNow = 1765000000;
    constexpr uint32_t kToday = 1764979200;
    constexpr uint32_t kTomorrow = kToday + 24 * kHour;

    ble_pool.Start("ble");
    state.Set<AS::clock>(kNow);
    state.Set<AS::timezone>(60);
    DoRunLoop();

    WHEN("all-day events for today and tomorrow arrive, as UTC midnight")
    {
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(2, kTomorrow, 24 * kHour, true));
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(1, kToday, 24 * kHour, true));
        // At UTC midnight, but not all-day
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(3, kTomorrow, kHour));
        DoRunLoop();

        THEN("they are moved to local midnight")
        {
            auto calendar = state.Get<AS::calendar>();
            REQUIRE(Titles(*calendar) ==
                    std::vector<std::string> {"Event 1", "Event 2", "Event 3"});
            CHECK(calendar->events[0].start == kToday - kHour);
            CHECK(calendar->events[1].start == kTomorrow - kHour);
            CHECK(calendar->events[2].start == kTomorrow);

            CHECK(calendar->events[0].IsAllDay(60));
            CHECK(calendar->events[1].IsAllDay(60));
            CHECK_FALSE(calendar->events[2].IsAllDay(60));
        }

        AND_WHEN("the timezone changes")
        {
            state.Set<AS::timezone>(120);
            DoRunLoop();

            THEN("they are moved to the new local midnight")
            {
                auto calendar = state.Get<AS::calendar>();
                REQUIRE(calendar->events.size() == 3);
                CHECK(calendar->events[0].start == kToday - 2 * kHour);
                CHECK(calendar->events[1].start == kTomorrow - 2 * kHour);
                CHECK(calendar->events[2].start == kTomorrow);
                CHECK(calendar->events[1].IsAllDay(120));
            }
        }

        AND_WHEN("time passes local midnight")
        {
            state.Set<AS::clock>(kTomorrow - kHour);
            AdvanceTimeAndRunLoop(seconds(kTomorrow - kHour - kNow) +
                                  GadgetBridgeProtocol::kCalendarEndMargin);

            THEN("today's event has ended")
            {
                CHECK(Titles(*state.Get<AS::calendar>()) ==
                      std::vector<std::string> {"Event 2", "Event 3"});
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the earliest calendar events are kept and published")
{
    constexpr uint32_t kNow = 1765000000;
    constexpr auto kStored = GadgetBridgeProtocol::kStoredCalendarEvents;
    constexpr auto kPublished = GadgetBridgeProtocol::kPublishedCalendarEvents;
    // More than can be stored. Event i starts after i + 1 hours
    constexpr auto kEvents = static_cast<int64_t>(kStored + 5);

    ble_pool.Start("ble");
    state.Set<AS::clock>(kNow);
    DoRunLoop();

    auto inject = [this](int64_t id) {
        srv.Inject(kRxCharacteristicUuid,
                   CalendarEventLine(id, kNow + (id + 1) * kHour, kHour / 2));
        DoRunLoop();
    };
    auto expected = [](int64_t first, int64_t count) {
        std::vector<std::string> out;
        for (auto id = first; id < first + count; id++)
        {
            out.push_back("Event " + std::to_string(id));
        }
        return out;
    };

    WHEN("events arrive, the latest first")
    {
        for (auto id = kEvents - 1; id >= 0; id--)
        {
            inject(id);
        }

        THEN("the first ones are published")
        {
            CHECK(Titles(*state.Get<AS::calendar>()) == expected(0, kPublished));
        }

        AND_WHEN("all but the last two stored have ended")
        {
            state.Set<AS::clock>(kNow + (kStored - 2) * kHour + kHour / 2);
            AdvanceTimeAndRunLoop(seconds((kStored - 2) * kHour + kHour / 2) +
                                  GadgetBridgeProtocol::kCalendarEndMargin);

            THEN("those are published, but not the dropped later ones")
            {
                CHECK(Titles(*state.Get<AS::calendar>()) == expected(kStored - 2, 2));
            }
        }
    }

    WHEN("events arrive, the earliest first")
    {
        for (auto id = 0; id < kEvents; id++)
        {
            inject(id);
        }

        THEN("the first ones are published")
        {
            CHECK(Titles(*state.Get<AS::calendar>()) == expected(0, kPublished));
        }

        AND_WHEN("all but the last two stored have ended")
        {
            state.Set<AS::clock>(kNow + (kStored - 2) * kHour + kHour / 2);
            AdvanceTimeAndRunLoop(seconds((kStored - 2) * kHour + kHour / 2) +
                                  GadgetBridgeProtocol::kCalendarEndMargin);

            THEN("those are published, but not the dropped later ones")
            {
                CHECK(Titles(*state.Get<AS::calendar>()) == expected(kStored - 2, 2));
            }
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "the calendar is synced with Gadgetbridge when events are missing")
{
    constexpr uint32_t kNow = 1765000000;
    constexpr auto kStored = static_cast<int64_t>(GadgetBridgeProtocol::kStoredCalendarEvents);

    ble_pool.Start("ble");
    auto tx = hal::detail::StringToUuid128(kTxCharacteristicUuid);
    state.Set<AS::clock>(kNow);
    DoRunLoop();

    // Event i starts after i + 1 hours, and lasts half an hour
    auto inject = [this](int64_t id) {
        srv.Inject(kRxCharacteristicUuid,
                   CalendarEventLine(id, kNow + (id + 1) * kHour, kHour / 2));
        DoRunLoop();
    };
    auto sync_request = [](int64_t first, int64_t count) {
        std::vector<int64_t> ids;
        for (auto id = first; id < first + count; id++)
        {
            ids.push_back(id);
        }
        return JsonWriter().Add("t", "force_calendar_sync").Add("ids", ids).ToString() + "\r\n";
    };
    auto reconnect = [this]() {
        state.Set<AS::bluetooth::connected>(false);
        DoRunLoop();
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();
    };

    WHEN("the phone connects")
    {
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();
        auto directly = srv.notified[tx[0]];
        AdvanceTimeAndRunLoop(GadgetBridgeProtocol::kCalendarSyncDelay);

        THEN("a sync is requested after a delay, since nothing is stored after boot")
        {
            CHECK_FALSE(directly.contains("force_calendar_sync"));
            CHECK(srv.notified[tx[0]].ends_with(kCalendarSyncRequest));
        }

        AND_WHEN("it reconnects")
        {
            srv.notified[tx[0]].clear();
            reconnect();
            AdvanceTimeAndRunLoop(GadgetBridgeProtocol::kCalendarSyncDelay);

            THEN("no sync is requested again")
            {
                CHECK_FALSE(srv.notified[tx[0]].contains("force_calendar_sync"));
            }
        }

        AND_WHEN("Gadgetbridge asks for a sync")
        {
            inject(0);
            srv.notified[tx[0]].clear();
            srv.Inject(kRxCharacteristicUuid, "\x10GB({\"t\":\"force_calendar_sync_start\"})\n");
            DoRunLoop();

            THEN("the stored ids are sent, also when not needed")
            {
                CHECK(srv.notified[tx[0]] == sync_request(0, 1));
            }
        }

        AND_WHEN("more events than can be stored arrive, in order")
        {
            srv.notified[tx[0]].clear();
            for (auto id = 0; id < kStored + 5; id++)
            {
                inject(id);
            }

            THEN("no sync is requested, since there's no room")
            {
                CHECK_FALSE(srv.notified[tx[0]].contains("force_calendar_sync"));
            }

            AND_WHEN("the first event ends")
            {
                srv.notified[tx[0]].clear();
                state.Set<AS::clock>(kNow + kHour + kHour / 2);
                AdvanceTimeAndRunLoop(seconds(kHour + kHour / 2) +
                                      GadgetBridgeProtocol::kCalendarEndMargin);

                THEN("a sync is requested, with the stored events")
                {
                    CHECK(srv.notified[tx[0]] == sync_request(1, kStored - 1));
                }

                AND_WHEN("the next event ends")
                {
                    srv.notified[tx[0]].clear();
                    state.Set<AS::clock>(kNow + 2 * kHour + kHour / 2);
                    AdvanceTimeAndRunLoop(seconds(kHour) +
                                          GadgetBridgeProtocol::kCalendarEndMargin);

                    THEN("no sync is requested again")
                    {
                        CHECK(srv.notified[tx[0]] == "");
                        CHECK(state.Get<AS::calendar>()->events.front().title == "Event 2");
                    }
                }
            }

            AND_WHEN("the first event ends while disconnected")
            {
                state.Set<AS::bluetooth::connected>(false);
                DoRunLoop();
                srv.notified[tx[0]].clear();

                state.Set<AS::clock>(kNow + kHour + kHour / 2);
                AdvanceTimeAndRunLoop(seconds(kHour + kHour / 2) +
                                      GadgetBridgeProtocol::kCalendarEndMargin);
                auto while_disconnected = srv.notified[tx[0]];

                state.Set<AS::bluetooth::connected>(true);
                DoRunLoop();
                AdvanceTimeAndRunLoop(GadgetBridgeProtocol::kCalendarSyncDelay);

                THEN("the sync is requested on the next connect")
                {
                    CHECK(while_disconnected == "");
                    CHECK(srv.notified[tx[0]].ends_with(sync_request(1, kStored - 1)));
                }
            }
        }
    }

    WHEN("events are stored before the first connect")
    {
        inject(1);
        inject(0);
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();
        AdvanceTimeAndRunLoop(GadgetBridgeProtocol::kCalendarSyncDelay);

        THEN("they are listed in the sync request")
        {
            CHECK(
                srv.notified[tx[0]].ends_with("{\"t\":\"force_calendar_sync\",\"ids\":[1,0]}\r\n"));
        }
    }

    WHEN("the phone disconnects before the sync request")
    {
        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();
        state.Set<AS::bluetooth::connected>(false);
        DoRunLoop();
        AdvanceTimeAndRunLoop(GadgetBridgeProtocol::kCalendarSyncDelay);
        auto while_disconnected = srv.notified[tx[0]];

        state.Set<AS::bluetooth::connected>(true);
        DoRunLoop();
        AdvanceTimeAndRunLoop(GadgetBridgeProtocol::kCalendarSyncDelay);

        THEN("it's requested after the next connect")
        {
            CHECK_FALSE(while_disconnected.contains("force_calendar_sync"));
            CHECK(srv.notified[tx[0]].ends_with(kCalendarSyncRequest));
        }
    }
}

TEST_CASE_FIXTURE(Fixture, "calendar events can arrive before the clock is set")
{
    constexpr uint32_t kNow = 1765000000;

    ble_pool.Start("ble");

    WHEN("an event arrives")
    {
        srv.Inject(kRxCharacteristicUuid, CalendarEventLine(1, kNow + kHour, kHour));
        DoRunLoop();

        THEN("it's published, and marked as received")
        {
            auto calendar = state.Get<AS::calendar>();
            CHECK(Titles(*calendar) == std::vector<std::string> {"Event 1"});
            CHECK(calendar->updated == 1);
        }

        AND_WHEN("the clock is set to after its end")
        {
            state.Set<AS::clock>(kNow + 3 * kHour);
            DoRunLoop();
            auto before = Titles(*state.Get<AS::calendar>());

            // Checked again each minute until then
            AdvanceTimeAndRunLoop(1min);

            THEN("it's removed within a minute")
            {
                CHECK(before == std::vector<std::string> {"Event 1"});

                auto calendar = state.Get<AS::calendar>();
                CHECK(calendar->events.empty());
                CHECK(calendar->updated == 1);
            }
        }
    }
}

TEST_SUITE_END();
