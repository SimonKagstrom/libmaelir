// The messages specific to the unittests
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <tuple>

namespace MSG
{

struct gregor
{
    std::string caller_number;
    std::string caller_name;
};

struct samsa
{
};

// Small and trivially copyable
struct grete
{
    uint16_t violin;
    uint8_t string;
};

// Trivially copyable, but too large to be inline
struct apple
{
    std::array<uint32_t, 4> bruises;
};

// Small, but not trivially copyable
struct lodger
{
    explicit lodger(uint8_t id)
        : number(id)
    {
    }

    lodger(const lodger& other)
        : number(other.number)
    {
    }

    uint8_t number;
};

// Als UnittestMessages Eines Morgens...
using UnittestMessages = std::tuple<gregor, samsa, grete, apple, lodger>;

} // namespace MSG
