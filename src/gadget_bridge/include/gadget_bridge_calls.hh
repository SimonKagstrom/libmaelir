#pragma once

#include "application_state.hh"
#include "gadget_bridge_sender.hh"
#include "json_object.hh"
#include "messages.hh"
#include "post_office.hh"
#include "timer_manager.hh"

#include <string_view>

/** Phone calls: forwarded as messages and AS::call_ongoing, and controlled from the watch */
class GadgetBridgeCalls
{
public:
    /// A call is ended after this, in case the end is lost (e.g., seen in a car)
    static constexpr milliseconds kCallTimeout = 10min;

    GadgetBridgeCalls(os::TimerManager& timer_manager,
                      ApplicationState& state,
                      PostOffice<MSG::AllMessages>& post_office,
                      GadgetBridgeSender& sender);

    /** Handle "call", i.e., a call starting or ending on the phone */
    void Handle(const JsonObject& json);

    /** The user answered the call */
    void Answer();

    /** The user declined the (incoming) call */
    void Decline();

    /** The user hung up */
    void Hangup();

private:
    void SendControl(std::string_view command);
    // Set AS::call_ongoing, and (re)start the timeout
    void Started();
    void Ended();

    os::TimerManager& m_timer_manager;
    ApplicationState& m_state;
    PostOffice<MSG::AllMessages>& m_post_office;
    GadgetBridgeSender& m_sender;

    os::TimerHandle m_timeout;
};
