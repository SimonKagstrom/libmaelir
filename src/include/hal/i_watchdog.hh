#pragma once

namespace hal
{

class IWatchdog
{
public:
    virtual ~IWatchdog() = default;

    /// Restart the timeout, after which the watchdog resets the CPU. Can be called from any thread
    virtual void Pet() = 0;
};

} // namespace hal
