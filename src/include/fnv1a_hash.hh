#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace detail
{
constexpr uint32_t kFnv1aOffsetBasis = 2166136261u;
constexpr uint32_t kFnv1aPrime = 16777619u;
} // namespace detail

/// 32-bit FNV-1a, e.g., to detect changes to configuration files
inline uint32_t
Fnv1aHash(std::span<const std::byte> data)
{
    uint32_t hash = detail::kFnv1aOffsetBasis;

    for (auto byte : data)
    {
        hash ^= std::to_integer<uint32_t>(byte);
        hash *= detail::kFnv1aPrime;
    }

    return hash;
}

/// As above, but also at compile time, e.g., for the name hashes of the application state
constexpr uint32_t
Fnv1aHash(std::string_view text)
{
    uint32_t hash = detail::kFnv1aOffsetBasis;

    for (auto c : text)
    {
        hash ^= static_cast<uint8_t>(c);
        hash *= detail::kFnv1aPrime;
    }

    return hash;
}
