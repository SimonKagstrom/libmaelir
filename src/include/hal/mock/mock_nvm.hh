#pragma once

#include "../i_nvm.hh"

#include <trompeloeil/mock.hpp>

class MockNvm final : public hal::INvm
{
public:
    MAKE_MOCK0(Commit, void(), override);
    MAKE_MOCK0(EraseAll, void(), override);
    MAKE_MOCK1(EraseKey, void(uint32_t key), override);
    MAKE_MOCK2(GetBlob, std::optional<size_t>(uint32_t key, std::span<uint8_t> data), override);
    MAKE_MOCK2(SetBlob, void(uint32_t key, std::span<const uint8_t> data), override);
};
