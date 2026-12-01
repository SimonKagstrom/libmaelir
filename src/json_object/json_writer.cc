#include "json_writer.hh"

#include <array>

namespace
{

constexpr auto kHexDigits = std::string_view("0123456789abcdef");

// The quoted and escaped string
std::string
Quote(std::string_view s)
{
    std::string out = "\"";
    for (auto c : s)
    {
        switch (c)
        {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (const auto byte = static_cast<uint8_t>(c); byte < 0x20)
            {
                out += "\\u00";
                out += kHexDigits[byte >> 4];
                out += kHexDigits[byte & 0xf];
            }
            else
            {
                out += c;
            }
        }
    }
    out += '"';

    return out;
}

} // namespace

JsonWriter&
JsonWriter::Add(std::string_view key, std::string_view value)
{
    AddKey(key);
    m_members += Quote(value);

    return *this;
}

JsonWriter&
JsonWriter::Add(std::string_view key, bool value)
{
    AddKey(key);
    m_members += value ? "true" : "false";

    return *this;
}

JsonWriter&
JsonWriter::AddInteger(std::string_view key, int64_t value)
{
    // By hand, since std::format and std::to_chars (a 201 byte table) use much more stack
    std::array<char, 24> buffer;
    auto first = buffer.end();
    auto magnitude = value < 0 ? 0 - static_cast<uint64_t>(value) : static_cast<uint64_t>(value);
    do
    {
        *--first = static_cast<char>('0' + magnitude % 10);
        magnitude /= 10;
    } while (magnitude != 0);
    if (value < 0)
    {
        *--first = '-';
    }

    AddKey(key);
    m_members.append(first, buffer.end());

    return *this;
}

std::string
JsonWriter::ToString() const
{
    return "{" + m_members + "}";
}

void
JsonWriter::AddKey(std::string_view key)
{
    if (!m_members.empty())
    {
        m_members += ',';
    }
    m_members += Quote(key);
    m_members += ':';
}
