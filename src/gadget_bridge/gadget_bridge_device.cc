#include "gadget_bridge_device.hh"

#include "json_writer.hh"

GadgetBridgeDevice::GadgetBridgeDevice(ApplicationState& state,
                                       PostOffice<MSG::AllMessages>& post_office,
                                       GadgetBridgeSender& sender)
    : m_state(state)
    , m_post_office(post_office)
    , m_sender(sender)
{
}

void
GadgetBridgeDevice::SendStatus(uint8_t soc, bool charging)
{
    // Gadgetbridge reads "chg" with getInt(), so 0/1 rather than a JSON bool
    m_sender.Send(
        JsonWriter().Add("t", "status").Add("bat", soc).Add("chg", charging ? 1 : 0).ToString());
}

void
GadgetBridgeDevice::AddSteps(const MSG::send_steps& steps)
{
    if (m_state.Get<AS::bluetooth::connected>())
    {
        SendSteps(steps);
        return;
    }

    if (steps.steps == 0)
    {
        return;
    }

    if (m_unsent_steps.full())
    {
        // Keeps the total right, but not the time
        m_unsent_steps.back().steps += steps.steps;
    }
    else
    {
        m_unsent_steps.push_back(steps);
    }
}

void
GadgetBridgeDevice::OnConnected()
{
    if (const auto version = m_state.Get<AS::software_version>(); !version->empty())
    {
        m_sender.Send(JsonWriter().Add("t", "ver").Add("fw", *version).ToString());
    }

    for (const auto& steps : m_unsent_steps)
    {
        SendSteps(steps);
    }
    m_unsent_steps.clear();
}

void
GadgetBridgeDevice::HandleGpsActiveRequest()
{
    // Always off, since Gadgetbridge otherwise starts sending the position of the phone
    m_sender.Send(JsonWriter().Add("t", "gps_power").Add("status", false).ToString());
}

void
GadgetBridgeDevice::FindPhone()
{
    m_sender.Send(JsonWriter().Add("t", "findPhone").Add("n", true).ToString());
}

void
GadgetBridgeDevice::HandleFind(const JsonObject& json)
{
    // {"t":"find","n":true}, and false when stopped on the phone
    if (const auto active = json.Get<bool>("n"))
    {
        m_post_office.Send<MSG::find_device>({*active});
    }
}

void
GadgetBridgeDevice::SendSteps(const MSG::send_steps& steps)
{
    /*
     * An activity sample, as the Bangle.js sends every 10 minutes. Gadgetbridge sums the steps:
     *
     * {"t":"act","ts":1798279200000,"stp":812}
     *
     * The time is in milliseconds. Without it, Gadgetbridge uses the time of reception.
     */
    auto message = JsonWriter();
    message.Add("t", "act");
    if (steps.utc != 0)
    {
        message.Add("ts", static_cast<int64_t>(steps.utc) * 1000);
    }
    m_sender.Send(message.Add("stp", steps.steps).ToString());
}
