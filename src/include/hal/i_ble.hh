#pragma once

#include "event_notifier.hh"
#include "listener_cookie.hh"
#include "time.hh"

#include <functional>
#include <optional>

namespace hal
{

/**
 * @brief The BLE stack: running it, and the connection from the peer
 *
 * Implemented together with IBleServer and/or IBleClient, whose callbacks are called from
 * PollEvents().
 */
class IBle
{
public:
    virtual ~IBle() = default;

    /**
     * @brief Get notified when a peer connects or disconnects
     *
     * Connected is reported once the peer can receive notifications, i.e., when it has
     * subscribed to a notify characteristic (if there are any).
     */
    virtual ListenerCookie AttachConnectionListener(std::function<void(bool connected)> cb) = 0;

    /**
     * @brief Start the BLE stack
     *
     * @param notifier notified when there are events to handle with PollEvents, by
     * implementations which don't need polling
     */
    virtual void Start(IEventNotifier& notifier) = 0;

    /**
     * @brief Enable or disable connections from peers, e.g., to save power. Enabled by default
     *
     * Disabled, the peer is disconnected (reported as usual) and advertising stops. Can be
     * called before Start(), which then doesn't advertise.
     */
    virtual void SetEnabled(bool enabled) = 0;

    /**
     * @brief Handle pending BLE events, i.e., call the callbacks, on the calling thread
     *
     * @return when to call this again: periodically if the implementation needs polling, or for
     * something timed such as slower advertising. nullopt if nothing is due, for implementations
     * which notify when there are events (which saves power by not waking up periodically)
     */
    virtual std::optional<milliseconds> PollEvents() = 0;
};

} // namespace hal
