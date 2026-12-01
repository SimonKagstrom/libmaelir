#include "json_object.hh"
#include "json_writer.hh"
#include "test.hh"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

TEST_SUITE_BEGIN("json_object");

TEST_CASE("a JSON object is parsed")
{
    auto json = JsonObject::Parse(
        R"( {"s": "aå\"b", "i": -2, "u": 4294967295, "f": 59.5, "o": {"x": [1, {"y": null}]}} )");
    REQUIRE(json);

    CHECK(json->Get<std::string>("s") == "aå\"b");
    CHECK(json->Get<int64_t>("i") == -2);
    CHECK(json->Get<uint32_t>("u") == 4294967295u);
    CHECK(json->Get<double>("f") == 59.5);
    CHECK(json->Get<float>("f") == 59.5f);

    CHECK(json->Contains("o"));
    CHECK_FALSE(json->Contains("x"));
    CHECK_FALSE(json->Get<std::string>("missing"));

    // Not null terminated: the closing brace is outside the view
    CHECK_FALSE(JsonObject::Parse(std::string_view(R"({"s": "abc"})").substr(0, 11)));

    // Exactly sized on the heap, so that reading past the end is caught by ASan
    for (const std::string_view text : {R"({"s": "abc"})", R"({"s": 12)", R"({"s": "ab)"})
    {
        CAPTURE(text);
        auto bytes = std::vector<std::byte>(text.size());
        std::ranges::copy(std::as_bytes(std::span(text)), bytes.begin());

        CHECK(JsonObject::Parse(bytes).has_value() == text.ends_with('}'));
    }

    // File contents
    const std::string_view file = "{\"s\": \"x\"}\r\n";
    auto from_bytes = JsonObject::Parse(std::as_bytes(std::span(file)));
    REQUIRE(from_bytes);
    CHECK(from_bytes->Get<std::string>("s") == "x");
}

TEST_CASE("values of the wrong type read as missing")
{
    auto json = JsonObject::Parse(R"({"s": 1, "n": null, "f": 1.5, "neg": -1, "big": 4294967296,
                                      "str": "17", "b": true, "a": [], "o": {}, "inf": -1e999,
                                      "big64": 9223372036854775808, "whole": 1.0,
                                      "float_inf": 1e39})");
    REQUIRE(json);

    CHECK_FALSE(json->Get<double>("inf"));
    CHECK_FALSE(json->Get<float>("inf"));
    CHECK_FALSE(json->Get<float>("str"));
    // Finite as a double, but not as a float
    CHECK(json->Get<double>("float_inf") == 1e39);
    CHECK_FALSE(json->Get<float>("float_inf"));
    CHECK_FALSE(json->Get<int64_t>("big64"));
    // Numbers are doubles, so a whole number with decimals is still an integer
    CHECK(json->Get<int64_t>("whole") == 1);

    CHECK(json->Contains("n"));
    CHECK_FALSE(json->Get<std::string>("s"));
    CHECK_FALSE(json->Get<std::string>("n"));
    CHECK_FALSE(json->Get<int64_t>("f"));
    CHECK_FALSE(json->Get<int64_t>("b"));
    CHECK_FALSE(json->Get<uint32_t>("neg"));
    CHECK_FALSE(json->Get<uint32_t>("big"));
    CHECK_FALSE(json->Get<double>("str"));
    CHECK_FALSE(json->Get<double>("n"));
    CHECK_FALSE(json->Get<double>("a"));
    CHECK_FALSE(json->Get<std::string>("o"));

    // The rest are still valid
    CHECK(json->Get<int64_t>("neg") == -1);
}

TEST_CASE("only complete JSON objects are parsed")
{
    for (const std::string text : {
             "",
             "garbage",
             "[]",
             "17",
             "null",
             R"("s")",
             R"({"s": "abc)",
             R"({"s": "abc")",
             R"({"s": "abc"}{)",
             R"({"s": "abc"} trailing)",
             R"({"s": nan})",
             R"({"s": [1,]})",
             R"({s: "abc"})",
             R"({"s": "\ud800"})",
             // Too deeply nested, which would use too much stack
             R"({"s": [[[[[[[[1]]]]]]]]})",
         })
    {
        CAPTURE(text);
        CHECK_FALSE(JsonObject::Parse(text));
    }

    // Within the nesting limit
    CHECK(JsonObject::Parse(R"({"s": [[[[[[[1]]]]]]]})"));
}

TEST_CASE("strings must be valid UTF-8")
{
    auto json = JsonObject::Parse("{\"latin1\": \"Hall\xe5\", \"overlong\": \"\xc0\xaf\", "
                                  "\"cut\": \"\xe2\x82\", \"surrogate\": \"\xed\xa0\x80\", "
                                  "\"too_big\": \"\xf4\x90\x80\x80\", \"lead\": \"\xf8\x80\", "
                                  "\"no_continuation\": \"\xc3\x41\", "
                                  "\"ok\": \"\xc3\xa5\xe2\x82\xac\xf0\x9f\x98\x80\", "
                                  "\"escaped\": \"\\u00e5\\ud83d\\ude00\"}");
    REQUIRE(json);

    for (auto key :
         {"latin1", "overlong", "cut", "surrogate", "too_big", "lead", "no_continuation"})
    {
        CAPTURE(key);
        CHECK(json->Contains(key));
        CHECK_FALSE(json->Get<std::string>(key));
    }

    CHECK(json->Get<std::string>("ok") == "\xc3\xa5\xe2\x82\xac\xf0\x9f\x98\x80");
    CHECK(json->Get<std::string>("escaped") == "\xc3\xa5\xf0\x9f\x98\x80");
}

TEST_CASE("the objects of an array are read")
{
    auto json = JsonObject::Parse(
        R"({"a": [{"s": "x"}, 17, null, "s", [], {"s": "y", "o": {"z": 1}}], "s": "x", "o": {}})");
    REQUIRE(json);

    auto objects = json->GetObjects("a");
    REQUIRE(objects.size() == 2);
    CHECK(objects[0].Get<std::string>("s") == "x");
    CHECK(objects[1].Get<std::string>("s") == "y");
    CHECK(objects[1].Contains("o"));

    // Not arrays
    CHECK(json->GetObjects("s").empty());
    CHECK(json->GetObjects("o").empty());
    CHECK(json->GetObjects("missing").empty());
}

TEST_CASE("a JSON object is written")
{
    CHECK(JsonWriter().ToString() == "{}");

    const auto text = JsonWriter()
                          .Add("t", "notify")
                          .Add("id", static_cast<int32_t>(-2))
                          .Add("bat", static_cast<uint8_t>(76))
                          .Add("big", 4294967295u)
                          .Add("on", true)
                          .Add("off", false)
                          .Add("s", std::string_view("a\"b\\c\ndå"))
                          .Add("ctrl", std::string_view("\r\t\x01\x1f"))
                          .Add("min", std::numeric_limits<int64_t>::min())
                          .Add("zero", 0)
                          .ToString();

    CHECK(text == R"({"t":"notify","id":-2,"bat":76,"big":4294967295,"on":true,"off":false,)"
                  R"("s":"a\"b\\c\nd)"
                  "å\","
                  R"("ctrl":"\r\t\u0001\u001f","min":-9223372036854775808,"zero":0})");

    // And read back
    auto json = JsonObject::Parse(text);
    REQUIRE(json);
    CHECK(json->Get<std::string>("s") == "a\"b\\c\ndå");
    CHECK(json->Get<std::string>("ctrl") == "\r\t\x01\x1f");
    CHECK(json->Get<int64_t>("id") == -2);
    CHECK(json->Get<int64_t>("min") == std::numeric_limits<int64_t>::min());
}

TEST_SUITE_END();
