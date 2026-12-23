#pragma once

#include "../i_nvm.hh"

#include <trompeloeil/mock.hpp>

class MockNvm final : public hal::INvm
{
public:
    MAKE_MOCK0(Commit, void(), override);
    MAKE_MOCK0(EraseAll, void(), override);
    MAKE_MOCK1(EraseKey, void(uint32_t key), override);
    MAKE_MOCK1(GetUint32_t, std::optional<uint32_t>(uint32_t key), override);
    MAKE_MOCK2(SetUint32_t, void(uint32_t key, uint32_t value), override);
    MAKE_MOCK1(GetString, std::optional<std::string>(uint32_t key), override);
    MAKE_MOCK2(SetString, void(uint32_t key, const std::string_view value), override);
};
