#include "gadget_bridge.hh"

GadgetBridge::GadgetBridge(hal::IBleServer& server,
                           ApplicationState& state,
                           PostOffice<MSG::AllMessages>& post_office,
                           std::optional<GadgetBridgeTracks::Storage> track_storage,
                           size_t max_line_length)
    : m_protocol(GetTimerManager(), state, post_office, GetNotifier(), track_storage)
    , m_transport(server, m_protocol, GetNotifier(), max_line_length)
{
}

std::optional<milliseconds>
GadgetBridge::OnActivation()
{
    m_transport.Poll();
    m_protocol.Poll();

    return std::nullopt;
}
