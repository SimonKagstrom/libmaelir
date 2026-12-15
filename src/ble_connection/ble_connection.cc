#include "ble_connection.hh"

BleConnection::BleConnection(hal::IBleServer& server, ApplicationState& state)
    : m_server(server)
    , m_state(state)
    , m_state_listener(m_state.AttachListener<AS::bluetooth::enabled>(GetNotifier()))
    , m_state_cache(state)
{
}

void
BleConnection::OnStartup()
{
    m_connection_listener = m_server.AttachConnectionListener(
        [this](bool connected) { m_state.Set<AS::bluetooth::connected>(connected); });

    // Before starting, so that it doesn't advertise if disabled
    m_server.SetEnabled(m_state_cache.Pull().Get<AS::bluetooth::enabled>());
    m_server.Start(GetNotifier());

    // Polled only if the server needs it. Others notify instead (see OnActivation)
    m_poller = StartTimer(0ms, [this]() { return m_server.PollEvents(); });
}

void
BleConnection::PollServer()
{
    // E.g., slower advertising after a while, also when this was a notification
    if (auto next = m_server.PollEvents())
    {
        m_poller = StartTimer(*next, [this]() { return m_server.PollEvents(); });
    }
}

std::optional<milliseconds>
BleConnection::OnActivation()
{
    m_state_cache.Pull().OnNewValue<AS::bluetooth::enabled>(
        [this](auto enabled) { m_server.SetEnabled(enabled); });

    // For servers which notify. Polling servers are handled by the timer
    PollServer();

    return std::nullopt;
}
