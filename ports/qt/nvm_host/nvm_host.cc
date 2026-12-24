#include "nvm_host.hh"

#include "nvm_key_name.hh"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <fmt/format.h>
#include <fstream>

namespace
{

bool
IsNumber(std::string_view text)
{
    return !text.empty() && std::ranges::all_of(text, [](auto c) { return c >= '0' && c <= '9'; });
}

/// The value of a line, as INvm stores it
std::vector<uint8_t>
Parse(std::string_view text)
{
    uint32_t number = 0;
    auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (IsNumber(text) && error == std::errc() && end == text.data() + text.size())
    {
        std::vector<uint8_t> out(sizeof(number));
        memcpy(out.data(), &number, sizeof(number));

        return out;
    }

    if (text.size() > 1 && text.size() % 2 == 1 && text.front() == '#')
    {
        std::vector<uint8_t> out;
        for (auto i = 1u; i < text.size(); i += 2)
        {
            uint8_t byte = 0;
            auto [byte_end, byte_error] =
                std::from_chars(text.data() + i, text.data() + i + 2, byte, 16);
            if (byte_error != std::errc() || byte_end != text.data() + i + 2)
            {
                break;
            }
            out.push_back(byte);
        }

        if (out.size() == text.size() / 2)
        {
            return out;
        }
    }

    // A string, with the NUL
    std::vector<uint8_t> out(text.begin(), text.end());
    out.push_back('\0');

    return out;
}

/// The value as text, which Parse() returns the same bytes for
std::string
Format(const std::vector<uint8_t>& value)
{
    const auto text = std::string_view(reinterpret_cast<const char*>(value.data()), value.size());

    // A string, readable in the file. Not if it would be parsed as something else
    if (!text.empty() && text.back() == '\0')
    {
        const auto characters = text.substr(0, text.size() - 1);

        if (characters.find_first_of(std::string_view("\0\r\n", 3)) == std::string_view::npos &&
            !characters.starts_with('#') && !IsNumber(characters))
        {
            return std::string(characters);
        }
    }

    if (value.size() == sizeof(uint32_t))
    {
        uint32_t number;
        memcpy(&number, value.data(), sizeof(number));

        return fmt::format("{}", number);
    }

    std::string out = "#";
    for (auto byte : value)
    {
        out += fmt::format("{:02x}", byte);
    }

    return out;
}

} // namespace

NvmHost::NvmHost(std::string_view file_name)
    : m_file_name(file_name)
{
    std::ifstream file(m_file_name);
    if (file.is_open())
    {
        std::string line;

        while (std::getline(file, line))
        {
            auto separator = line.find(':');
            if (separator == std::string::npos)
            {
                continue;
            }

            auto key = FromNvmKeyName(std::string_view(line).substr(0, separator));
            if (!key)
            {
                continue;
            }

            m_storage_cache[*key] = Parse(std::string_view(line).substr(separator + 1));
        }

        file.close();
    }
}

void
NvmHost::Commit()
{
    // Store the cache to file
    std::ofstream file(m_file_name);
    if (file.is_open())
    {
        for (const auto& [key, value] : m_storage_cache)
        {
            file << ToNvmKeyName(key).c_str() << ':' << Format(value) << '\n';
        }

        file.close();
    }
}

void
NvmHost::EraseAll()
{
    m_storage_cache.clear();
}

void
NvmHost::EraseKey(uint32_t key)
{
    m_storage_cache.erase(key);
}

std::optional<size_t>
NvmHost::GetBlob(uint32_t key, std::span<uint8_t> data)
{
    auto it = m_storage_cache.find(key);
    if (it == m_storage_cache.end())
    {
        return std::nullopt;
    }

    const auto& value = it->second;
    if (value.size() <= data.size())
    {
        std::ranges::copy(value, data.begin());
    }

    return value.size();
}

void
NvmHost::SetBlob(uint32_t key, std::span<const uint8_t> data)
{
    m_storage_cache[key] = std::vector<uint8_t>(data.begin(), data.end());
}
