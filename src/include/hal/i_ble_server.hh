#pragma once

#include "uuid_helper.hh"

#include <cstdint>
#include <functional>
#include <span>

namespace hal
{

/// A GATT service offered to the peer. Set it up before IBle::Start()
class IBleServer
{
public:
    virtual ~IBleServer() = default;

    virtual void SetServiceUuid128(Uuid128Span service_uuid) = 0;

    virtual void
    AddWriteGattCharacteristics(Uuid128Span uuid,
                                std::function<void(std::span<const uint8_t>)> data_cb) = 0;

    /// Add a characteristic which the peer can subscribe to notifications from
    virtual void AddNotifyGattCharacteristics(Uuid128Span uuid) = 0;

    /// Send data as notifications on a characteristic added with AddNotifyGattCharacteristics.
    /// Split into several notifications if larger than the MTU.
    virtual bool Notify(Uuid128Span uuid, std::span<const uint8_t> data) = 0;
};

} // namespace hal
