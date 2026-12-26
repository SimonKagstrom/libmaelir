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

void
AppendInteger(std::string& out, int64_t value)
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

    out.append(first, buffer.end());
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
    AddKey(key);
    AppendInteger(m_members, value);

    return *this;
}

JsonWriter&
JsonWriter::Add(std::string_view key, std::span<const int64_t> values)
{
    AddKey(key);
    m_members += '[';
    for (auto i = 0uz; i < values.size(); i++)
    {
        if (i != 0)
        {
            m_members += ',';
        }
        AppendInteger(m_members, values[i]);
    }
    m_members += ']';

    return *this;
}

JsonWriter&
JsonWriter::Add(std::string_view key, std::span<const std::string> values)
{
    AddKey(key);
    m_members += '[';
    for (auto i = 0uz; i < values.size(); i++)
    {
        if (i != 0)
        {
            m_members += ',';
        }
        m_members += Quote(values[i]);
    }
    m_members += ']';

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
