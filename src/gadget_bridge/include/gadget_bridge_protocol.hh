#pragma once

#include "application_state.hh"
#include "gadget_bridge_calendar.hh"
#include "gadget_bridge_calls.hh"
#include "gadget_bridge_device.hh"
#include "gadget_bridge_navigation.hh"
#include "gadget_bridge_notifications.hh"
#include "gadget_bridge_sender.hh"
#include "gadget_bridge_tracks.hh"
#include "gadget_bridge_weather.hh"
#include "messages.hh"
#include "post_office.hh"
#include "timer_manager.hh"

#include <functional>
#include <memory>
#include <optional>
#include <string_view>

/**
 * The Gadgetbridge (Bangle.js) protocol: parses lines from the phone and routes them, the
 * state changes and the messages to the parts handling them.
 *
 * AS::battery is optional, i.e., without it the battery status isn't sent.
 */
class GadgetBridgeProtocol
{
public:
    GadgetBridgeProtocol(os::TimerManager& timer_manager,
                         ApplicationState& state,
                         PostOffice<MSG::AllMessages>& post_office,
                         IEventNotifier& notifier,
                         std::optional<GadgetBridgeTracks::Storage> track_storage);

    /** Handle a complete line (without the newline) from Gadgetbridge */
    void PushLine(std::string_view line);

    /** Set how to send data back to Gadgetbridge */
    void SetSender(std::function<void(std::string_view)> sender);

    void Poll();

private:
    static constexpr auto kHasBattery =
        AS::battery::soc::IsPresent() && AS::battery::charging::IsPresent();

    PostOffice<MSG::AllMessages>& m_post_office;

    ListenerCookie m_state_listener;
    ApplicationState::PartialReadOnlyCache<AS::battery::soc,
                                           AS::battery::charging,
                                           AS::bluetooth::connected,
                                           AS::timezone>
        m_state_cache;

    std::unique_ptr<Mailbox<MSG::AllMessages>> m_mailbox;

    GadgetBridgeSender m_sender;
    GadgetBridgeCalendar m_calendar;
    GadgetBridgeCalls m_calls;
    GadgetBridgeDevice m_device;
    GadgetBridgeNavigation m_navigation;
    GadgetBridgeNotifications m_notifications;
    GadgetBridgeTracks m_tracks;
    GadgetBridgeWeather m_weather;
};
