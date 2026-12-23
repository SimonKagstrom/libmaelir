#pragma once

#include <charconv>
#include <cstdint>
#include <etl/string.h>
#include <optional>
#include <string_view>

/// An INvm key as a string, for implementations which store by strings
using NvmKeyName = etl::string<8>;

namespace detail
{
constexpr bool
IsAlphanumeric(uint32_t c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}
} // namespace detail

/**
 * @brief The name of @a key
 *
 * An alphanumeric character ('M') is itself, e.g., to keep what was stored when the keys were
 * strings, and other keys are 8 hex digits. The names therefore never collide.
 */
inline NvmKeyName
ToNvmKeyName(uint32_t key)
{
    if (detail::IsAlphanumeric(key))
    {
        return NvmKeyName(1, static_cast<char>(key));
    }

    NvmKeyName name(8, '0');
    for (auto i = 8; i > 0; i--)
    {
        name[i - 1] = "0123456789abcdef"[key & 0xf];
        key >>= 4;
    }

    return name;
}

/** The key from ToNvmKeyName(), or nullopt if @a name isn't one */
inline std::optional<uint32_t>
FromNvmKeyName(std::string_view name)
{
    if (name.size() == 1 && detail::IsAlphanumeric(static_cast<uint8_t>(name[0])))
    {
        return static_cast<uint8_t>(name[0]);
    }
    if (name.size() != 8)
    {
        return std::nullopt;
    }

    uint32_t key = 0;
    auto [end, error] = std::from_chars(name.data(), name.data() + name.size(), key, 16);
    if (error != std::errc() || end != name.data() + name.size())
    {
        return std::nullopt;
    }

    return key;
}
