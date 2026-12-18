#pragma once

#include <functional>
#include <string>
#include <string_view>

/** Sends JSON objects to Gadgetbridge, shared by the protocol parts */
class GadgetBridgeSender
{
public:
    /** Set how to send data to the phone. Nothing is sent before this */
    void SetSender(std::function<void(std::string_view)> sender);

    /** Send one JSON object, as a line */
    void Send(std::string json);

private:
    std::function<void(std::string_view)> m_sender {[](auto) {}};
};
