#include "gadget_bridge_calls.hh"

#include "gadget_bridge_parse.hh"
#include "json_writer.hh"

using namespace gadget_bridge;

GadgetBridgeCalls::GadgetBridgeCalls(os::TimerManager& timer_manager,
                                     ApplicationState& state,
                                     PostOffice<MSG::AllMessages>& post_office,
                                     GadgetBridgeSender& sender)
    : m_timer_manager(timer_manager)
    , m_state(state)
    , m_post_office(post_office)
    , m_sender(sender)
{
}

void
GadgetBridgeCalls::Handle(const JsonObject& json)
{
    /*
     * The cmd is the CallSpec command, so something like
     *
     * {"t":"call","cmd":"incoming","name":"Gregor Samsa","number":"+46701234567"}
     * {"t":"call","cmd":"start","name":"","number":""}   (answered)
     * {"t":"call","cmd":"outgoing","name":"Gregor Samsa","number":"+46701234567"}
     * {"t":"call","cmd":"end","name":"","number":""}     (hung up, rejected or missed)
     *
     * cmd can also be "accept", "reject" or "undefined".
     */
    const auto cmd = GetString(json, "cmd");

    if (cmd == "incoming")
    {
        m_post_office.Send<MSG::incoming_call>(
            {GetString(json, "number"), GetString(json, "name")});
        Started();
    }
    else if (cmd == "start")
    {
        // Answered, possibly on the phone
        m_post_office.Send<MSG::call_started>();
        Started();
    }
    else if (cmd == "outgoing")
    {
        // Made from the phone, so nothing to show here. Not followed by "start" when answered
        Started();
    }
    else if (cmd == "end" || cmd == "reject")
    {
        m_post_office.Send<MSG::call_ended>();
        Ended();
    }
}

void
GadgetBridgeCalls::Answer()
{
    SendControl("accept");
}

void
GadgetBridgeCalls::Decline()
{
    SendControl("reject");
    Ended();
}

void
GadgetBridgeCalls::Hangup()
{
    SendControl("end");
    Ended();
}

void
GadgetBridgeCalls::SendControl(std::string_view command)
{
    // Gadgetbridge maps "n" (case insensitive) to GBDeviceEventCallControl.Event
    m_sender.Send(JsonWriter().Add("t", "call").Add("n", command).ToString());
}

void
GadgetBridgeCalls::Started()
{
    m_state.Set<AS::call_ongoing>(true);
    m_timeout = m_timer_manager.StartTimer(kCallTimeout, [this]() {
        // As if ended from the phone, so that e.g., the incoming call screen is closed
        m_post_office.Send<MSG::call_ended>();
        Ended();

        return std::nullopt;
    });
}

void
GadgetBridgeCalls::Ended()
{
    m_state.Set<AS::call_ongoing>(false);
    m_timeout = nullptr;
}
