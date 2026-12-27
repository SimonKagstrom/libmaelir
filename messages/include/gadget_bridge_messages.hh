// Messages used by GadgetBridge, which applications using it include in their AllMessages
#pragma once

#include <cstdint>
#include <string>
#include <tuple>

namespace MSG
{

struct incoming_call
{
    std::string caller_number;
    std::string caller_name;
};

struct answer_call
{
};

struct decline_call
{
};

struct hangup_call
{
};

struct call_ended
{
};

// Answered, here or on the phone
struct call_started
{
};

struct message
{
    uint32_t id;
    std::string source;
    std::string title;
    std::string body;
};

// Phone dismisses message
struct dismiss_message
{
    uint32_t id;
};

// User dismisses message here, to dismiss it on the phone as well
struct user_dismissed_message
{
    uint32_t id;
};

// The steps since the last time, e.g., every 10 minutes. Kept until connected, if needed
struct send_steps
{
    uint32_t steps;
    // When they were taken, e.g., the start of the 10 minutes, or 0 if unknown. Should be unique,
    // since Gadgetbridge replaces samples with the same time
    uint32_t utc {0};
};

// Make the phone ring, to find it. It's stopped on the phone
struct find_phone
{
};

// The phone looks for this device, which should make itself noticed until stopped
struct find_device
{
    bool active;
};

using GadgetBridgeMessages = std::tuple<incoming_call,
                                        answer_call,
                                        decline_call,
                                        hangup_call,
                                        call_ended,
                                        call_started,
                                        message,
                                        dismiss_message,
                                        user_dismissed_message,
                                        send_steps,
                                        find_phone,
                                        find_device>;

} // namespace MSG
