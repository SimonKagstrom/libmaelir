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
GadgetBridgeDevice::AddSteps(uint32_t steps)
{
    m_unsent_steps += steps;
    SendUnsentSteps();
}

void
GadgetBridgeDevice::OnConnected()
{
    // Counted while disconnected
    if (m_unsent_steps > 0)
    {
        SendUnsentSteps();
    }
}

void
GadgetBridgeDevice::HandleGpsActiveRequest()
{
    // Has GPS
    m_sender.Send(JsonWriter()
                      .Add("t", "gps_power")
                      .Add("status", m_state.Get<AS::gps::status>() == GpsStatus::kPositionValid)
                      .ToString());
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
GadgetBridgeDevice::SendUnsentSteps()
{
    if (!m_state.Get<AS::bluetooth::connected>())
    {
        return;
    }

    // An activity sample, as the Bangle.js sends every 10 minutes. Gadgetbridge stores it with
    // the time of reception, and sums the steps
    m_sender.Send(JsonWriter().Add("t", "act").Add("stp", m_unsent_steps).ToString());
    m_unsent_steps = 0;
}
