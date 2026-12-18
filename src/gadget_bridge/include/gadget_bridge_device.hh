#pragma once

#include "application_state.hh"
#include "gadget_bridge_sender.hh"

/** The watch's own state, sent to the phone: battery, steps and GPS */
class GadgetBridgeDevice
{
public:
    GadgetBridgeDevice(ApplicationState& state, GadgetBridgeSender& sender);

    /** Send the battery status, e.g., on changes and connect */
    void SendStatus(uint8_t soc, bool charging);

    /** Add steps to send. They are sent now if connected, otherwise on the next connect */
    void AddSteps(uint32_t steps);

    /** The phone has connected: send what was counted while disconnected */
    void OnConnected();

    /** Handle "is_gps_active" */
    void HandleGpsActiveRequest();

private:
    // Send the steps not yet sent, if connected
    void SendUnsentSteps();

    ApplicationState& m_state;
    GadgetBridgeSender& m_sender;

    // From MSG::send_steps, not yet sent, e.g., while disconnected
    uint32_t m_unsent_steps {0};
};
