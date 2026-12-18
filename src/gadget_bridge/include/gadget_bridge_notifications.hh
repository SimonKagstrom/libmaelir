#pragma once

#include "gadget_bridge_sender.hh"
#include "json_object.hh"
#include "messages.hh"
#include "post_office.hh"

/** Phone notifications, forwarded as messages, and dismissed in both directions */
class GadgetBridgeNotifications
{
public:
    GadgetBridgeNotifications(PostOffice<MSG::AllMessages>& post_office,
                              GadgetBridgeSender& sender);

    /** Handle "notify", i.e., a new notification */
    void Handle(const JsonObject& json);

    /** Handle "notify-", i.e., a notification dismissed on the phone */
    void HandleRemoval(const JsonObject& json);

    /** The user dismissed the message with this id on the watch */
    void OnUserDismissed(uint32_t id);

private:
    PostOffice<MSG::AllMessages>& m_post_office;
    GadgetBridgeSender& m_sender;
};
