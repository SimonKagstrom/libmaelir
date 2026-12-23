#include "fnv1a_hash.hh"
#include "nvm_key_name.hh"
#include "test.hh"

TEST_SUITE_BEGIN("nvm_key_name");

TEST_CASE("NVM keys have names")
{
    GIVEN("alphanumeric character keys")
    {
        THEN("the name is the character")
        {
            CHECK(ToNvmKeyName('M') == "M");
            CHECK(ToNvmKeyName('6') == "6");
            CHECK(ToNvmKeyName('a') == "a");
            CHECK(ToNvmKeyName('z') == "z");
        }
    }

    GIVEN("other keys")
    {
        THEN("the name is 8 hex digits")
        {
            CHECK(ToNvmKeyName(0) == "00000000");
            CHECK(ToNvmKeyName(':') == "0000003a");
            CHECK(ToNvmKeyName(0x100 + 'M') == "0000014d");
            CHECK(ToNvmKeyName(0xdeadbeef) == "deadbeef");
            CHECK(ToNvmKeyName(Fnv1aHash("configuration::brightness_mode")).size() == 8);
        }
    }

    GIVEN("names")
    {
        THEN("they give their keys back")
        {
            for (auto key : {uint32_t {'M'},
                             uint32_t {'0'},
                             uint32_t {0},
                             uint32_t {':'},
                             uint32_t {0xffffffff},
                             Fnv1aHash("configuration::brightness_mode")})
            {
                const auto name = ToNvmKeyName(key);
                CHECK(FromNvmKeyName({name.data(), name.size()}) == key);
            }
        }
        AND_THEN("uppercase hex is also accepted")
        {
            CHECK(FromNvmKeyName("DEADBEEF") == 0xdeadbeef);
        }
    }

    GIVEN("what isn't a name")
    {
        THEN("there's no key")
        {
            CHECK(FromNvmKeyName("") == std::nullopt);
            CHECK(FromNvmKeyName(":") == std::nullopt);
            CHECK(FromNvmKeyName("MM") == std::nullopt);
            CHECK(FromNvmKeyName("0000000") == std::nullopt);
            CHECK(FromNvmKeyName("123456789") == std::nullopt);
            CHECK(FromNvmKeyName("0000000g") == std::nullopt);
            CHECK(FromNvmKeyName("-0000001") == std::nullopt);
        }
    }
}

TEST_SUITE_END();
