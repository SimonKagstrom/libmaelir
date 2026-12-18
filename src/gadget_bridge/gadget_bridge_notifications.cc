#include "gadget_bridge_notifications.hh"

#include "gadget_bridge_parse.hh"
#include "json_writer.hh"

using namespace gadget_bridge;

namespace
{

// The notification id (a Java int, so possibly negative), or nullopt if missing
std::optional<uint32_t>
GetNotificationId(const JsonObject& json)
{
    return json.Get<int64_t>("id").transform([](auto id) { return static_cast<uint32_t>(id); });
}

} // namespace

GadgetBridgeNotifications::GadgetBridgeNotifications(PostOffice<MSG::AllMessages>& post_office,
                                                     GadgetBridgeSender& sender)
    : m_post_office(post_office)
    , m_sender(sender)
{
}

void
GadgetBridgeNotifications::Handle(const JsonObject& json)
{
    /*
     * Something like (the text is cut by Gadgetbridge)
     *
     * {"t":"notify","id":1790422616,"src":"Gmail","title":"Prisjakt","subject":"","sender":"",
     *  "body":"Logga in för att behålla ditt konto\n...","reply":true,
     *  "actions":[{"title":"Archive"},{"title":"Delete"},{"title":"Mark as read"}]}
     *
     * For SMS, src is "SMS Message", the title the contact and sender/tel the number.
     */
    const auto id = GetNotificationId(json);
    if (!id)
    {
        return;
    }

    auto title = GetString(json, "title");
    if (title.empty())
    {
        title = GetString(json, "sender");
    }

    // E.g., an e-mail subject, which goes first in the text
    auto body = GetString(json, "body");
    if (auto subject = GetString(json, "subject"); !subject.empty())
    {
        body = body.empty() ? subject : subject + "\n" + body;
    }

    m_post_office.Send<MSG::message>({*id, GetString(json, "src"), title, body});
}

void
GadgetBridgeNotifications::HandleRemoval(const JsonObject& json)
{
    // Dismissed on the phone: {"t":"notify-","id":1790422616}
    if (const auto id = GetNotificationId(json))
    {
        m_post_office.Send<MSG::dismiss_message>({*id});
    }
}

void
GadgetBridgeNotifications::OnUserDismissed(uint32_t id)
{
    // Back to a Java int, which Gadgetbridge maps to its notification
    m_sender.Send(JsonWriter()
                      .Add("t", "notify")
                      .Add("id", static_cast<int32_t>(id))
                      .Add("n", "DISMISS")
                      .ToString());
}
