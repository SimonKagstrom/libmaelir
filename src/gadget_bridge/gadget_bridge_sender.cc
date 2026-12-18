#include "gadget_bridge_sender.hh"

#include <cstdio>

void
GadgetBridgeSender::SetSender(std::function<void(std::string_view)> sender)
{
    m_sender = std::move(sender);
}

void
GadgetBridgeSender::Send(std::string json)
{
    // Like the Bangle.js (Espruino println), send one JSON object per line. Gadgetbridge
    // unconditionally strips the character before the \n, so \r\n is required.
    printf("GB TX: %s\n", json.c_str());
    json += "\r\n";
    m_sender(json);
}
