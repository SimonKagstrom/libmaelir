#pragma once

#include "application_state.hh"
#include "gadget_bridge_sender.hh"
#include "json_object.hh"
#include "messages.hh"
#include "post_office.hh"

#include <etl/vector.h>

/** The watch's own state, sent to the phone (version, battery and steps), and finding each other */
class GadgetBridgeDevice
{
public:
    /// Kept while disconnected. 8 hours of walking, with the steps every 10 minutes
    static constexpr size_t kMaxUnsentSteps = 48;

    GadgetBridgeDevice(ApplicationState& state,
                       PostOffice<MSG::AllMessages>& post_office,
                       GadgetBridgeSender& sender);

    /** Send the battery status, e.g., on changes and connect */
    void SendStatus(uint8_t soc, bool charging);

    /** Send steps now if connected, otherwise on the next connect */
    void AddSteps(const MSG::send_steps& steps);

    /** The phone has connected: send the version, and what was counted while disconnected */
    void OnConnected();

    /** Handle "is_gps_active" */
    void HandleGpsActiveRequest();

    /** Make the phone ring. Does nothing while disconnected */
    void FindPhone();

    /** Handle "find", i.e., the phone looks for this device */
    void HandleFind(const JsonObject& json);

private:
    void SendSteps(const MSG::send_steps& steps);

    ApplicationState& m_state;
    PostOffice<MSG::AllMessages>& m_post_office;
    GadgetBridgeSender& m_sender;

    // From while disconnected, oldest first. Without those of zero steps
    etl::vector<MSG::send_steps, kMaxUnsentSteps> m_unsent_steps;
};
