#pragma once

#include "application_state.hh"
#include "gadget_bridge_sender.hh"
#include "json_object.hh"
#include "messages.hh"
#include "post_office.hh"

/** The watch's own state, sent to the phone (version, battery and steps), and finding each other */
class GadgetBridgeDevice
{
public:
    GadgetBridgeDevice(ApplicationState& state,
                       PostOffice<MSG::AllMessages>& post_office,
                       GadgetBridgeSender& sender);

    /** Send the battery status, e.g., on changes and connect */
    void SendStatus(uint8_t soc, bool charging);

    /** Add steps to send. They are sent now if connected, otherwise on the next connect */
    void AddSteps(uint32_t steps);

    /** The phone has connected: send the version, and what was counted while disconnected */
    void OnConnected();

    /** Handle "is_gps_active" */
    void HandleGpsActiveRequest();

    /** Make the phone ring. Does nothing while disconnected */
    void FindPhone();

    /** Handle "find", i.e., the phone looks for this device */
    void HandleFind(const JsonObject& json);

private:
    // Send the steps not yet sent, if connected
    void SendUnsentSteps();

    ApplicationState& m_state;
    PostOffice<MSG::AllMessages>& m_post_office;
    GadgetBridgeSender& m_sender;

    // From MSG::send_steps, not yet sent, e.g., while disconnected
    uint32_t m_unsent_steps {0};
};
