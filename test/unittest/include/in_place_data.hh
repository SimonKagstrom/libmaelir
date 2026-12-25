#pragma once

#include <array>
#include <cstdint>

// An application state value which can't be copied, moved or compared, so it must be used in place
struct InPlaceData
{
    InPlaceData() = default;

    InPlaceData(const InPlaceData&) = delete;
    InPlaceData& operator=(const InPlaceData&) = delete;
    InPlaceData(InPlaceData&&) = delete;
    InPlaceData& operator=(InPlaceData&&) = delete;

    std::array<uint8_t, 512> buffer {};
    uint32_t count {3};
};
