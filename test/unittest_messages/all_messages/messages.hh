// The list of all messages for unittests
#pragma once

#include "common_messages.hh"
#include "gadget_bridge_messages.hh"
#include "message_helpers.hh"
#include "ota_messages.hh"
#include "unittest_messages.hh"

#include <cstddef>
#include <cstdint>

namespace MSG
{

using AllMessages =
    ConcatMessages<CommonMessages, GadgetBridgeMessages, OtaMessages, UnittestMessages>;

constexpr auto kMessageCount = std::tuple_size_v<AllMessages>;

template <typename T>
consteval uint8_t
IndexOf()
{
    return detail::IndexOfImpl<T, AllMessages>::Get();
}

} // namespace MSG
