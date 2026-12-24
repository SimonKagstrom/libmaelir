// INvm, through the host implementation in a temporary file
#include "nvm_host.hh"
#include "nvm_key_name.hh"
#include "test.hh"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace
{

// Without padding, so that all bytes are known
struct Big
{
    uint32_t a;
    uint16_t b;
    uint8_t c;
    uint8_t d;

    bool operator==(const Big& other) const = default;
};
static_assert(sizeof(Big) == 8);

constexpr Big kBig {.a = 0x12345678, .b = 0xabcd, .c = 7, .d = 9};

enum class Mode : uint8_t
{
    kOff,
    kOn,
};

class Fixture
{
public:
    ~Fixture()
    {
        std::error_code ec;
        std::filesystem::remove(m_path, ec);
    }

    void WriteFile(std::string_view contents)
    {
        std::ofstream(m_path) << contents;
    }

    std::string ReadFile() const
    {
        std::ostringstream out;
        out << std::ifstream(m_path).rdbuf();

        return out.str();
    }

    std::string Line(uint32_t key, std::string_view value) const
    {
        return std::string(ToNvmKeyName(key).c_str()) + ":" + std::string(value) + "\n";
    }

    /// The NVM, as after a restart
    NvmHost Reopen() const
    {
        return NvmHost(m_path.string());
    }

private:
    static inline unsigned m_count {0};

    // Unique per test, and per process if several run in parallel
    const std::filesystem::path m_path {
        std::filesystem::temp_directory_path() /
        ("test_nvm_host_" + std::to_string(getpid()) + "_" + std::to_string(m_count++))};

public:
    NvmHost nvm {m_path.string()};
};

} // namespace

TEST_SUITE_BEGIN("nvm_host");

TEST_CASE_FIXTURE(Fixture, "values are read back with their types")
{
    CHECK(nvm.Get<uint32_t>(1) == std::nullopt);

    nvm.Set<uint32_t>(1, 0xdeadbeef);
    nvm.Set<bool>(2, true);
    nvm.Set<Mode>(3, Mode::kOn);
    nvm.Set<std::string>(4, "hello");
    nvm.Set<std::string>(5, "");
    nvm.Set(6, kBig);

    CHECK(nvm.Get<uint32_t>(1) == 0xdeadbeef);
    CHECK(nvm.Get<bool>(2) == true);
    CHECK(nvm.Get<Mode>(3) == Mode::kOn);
    CHECK(nvm.Get<std::string>(4) == "hello");
    CHECK(nvm.Get<std::string>(5) == "");
    CHECK(nvm.Get<Big>(6) == kBig);

    // Small values are stored as uint32_t
    CHECK(nvm.Get<uint32_t>(2) == 1);

    // Not with another size
    CHECK(nvm.Get<Big>(1) == std::nullopt);
    CHECK(nvm.Get<uint32_t>(6) == std::nullopt);

    nvm.EraseKey(6);
    CHECK(nvm.Get<Big>(6) == std::nullopt);
    CHECK(nvm.Get<uint32_t>(1) == 0xdeadbeef);
}

TEST_CASE_FIXTURE(Fixture, "the values are kept in the file")
{
    // Also those which could look like other types in the file
    const std::vector<std::string> strings {
        "hello", "", "123", "12345678901234", "#00", "a:b", "#", "1a"};

    nvm.Set<uint32_t>('M', 17);
    nvm.Set(1, kBig);
    for (auto i = 0u; i < strings.size(); i++)
    {
        nvm.Set(10 + i, strings[i]);
    }
    // Bytes which are also a string, "abc"
    nvm.Set<uint32_t>(2, 0x00636261);
    nvm.Commit();

    auto reopened = Reopen();
    CHECK(reopened.Get<uint32_t>('M') == 17);
    CHECK(reopened.Get<Big>(1) == kBig);
    for (auto i = 0u; i < strings.size(); i++)
    {
        CHECK(reopened.Get<std::string>(10 + i) == strings[i]);
    }
    CHECK(reopened.Get<uint32_t>(2) == 0x00636261);

    AND_THEN("numbers and strings are readable")
    {
        const auto contents = ReadFile();

        CHECK(contents.find(Line('M', "17")) != std::string::npos);
        CHECK(contents.find(Line(10, "hello")) != std::string::npos);
        CHECK(contents.find(Line(1, "#78563412cdab0709")) != std::string::npos);
    }
}

TEST_CASE_FIXTURE(Fixture, "files from before the blobs are read")
{
    WriteFile(Line('M', "4711") + Line(1, "a string") + Line(2, ""));

    auto old = Reopen();
    CHECK(old.Get<uint32_t>('M') == 4711);
    CHECK(old.Get<std::string>(1) == "a string");
    CHECK(old.Get<std::string>(2) == "");
}

TEST_SUITE_END();
