#include "nvm_host.hh"

#include "nvm_key_name.hh"

#include <charconv>
#include <fstream>
#include <iostream>

NvmHost::NvmHost(std::string_view file_name)
    : m_file_name(file_name)
{
    // Read the file (name:value lines, see ToNvmKeyName()). The format doesn't say which values
    // are strings, so values with only digits are numbers, and the rest (also empty ones) strings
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

            auto value = std::string_view(line).substr(separator + 1);

            uint32_t number = 0;
            auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!value.empty() && error == std::errc() && end == value.data() + value.size())
            {
                m_storage_cache[*key] = number;
            }
            else
            {
                m_storage_cache_string[*key] = std::string(value);
            }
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
            file << ToNvmKeyName(key).c_str() << ':' << value << '\n';
        }
        for (const auto& [key, value] : m_storage_cache_string)
        {
            file << ToNvmKeyName(key).c_str() << ':' << value << '\n';
        }

        file.close();
    }
}

void
NvmHost::EraseAll()
{
    m_storage_cache.clear();
    m_storage_cache_string.clear();
}

void
NvmHost::EraseKey(uint32_t key)
{
    m_storage_cache.erase(key);
    m_storage_cache_string.erase(key);
}


std::optional<uint32_t>
NvmHost::GetUint32_t(uint32_t key)
{
    if (auto it = m_storage_cache.find(key); it != m_storage_cache.end())
    {
        return it->second;
    }

    return std::nullopt;
}

void
NvmHost::SetUint32_t(uint32_t key, uint32_t value)
{
    m_storage_cache[key] = value;
}

std::optional<std::string>
NvmHost::GetString(uint32_t key)
{
    if (auto it = m_storage_cache_string.find(key); it != m_storage_cache_string.end())
    {
        return it->second;
    }

    return std::nullopt;
}

void
NvmHost::SetString(uint32_t key, const std::string_view value)
{
    m_storage_cache_string[key] = std::string(value);
}
