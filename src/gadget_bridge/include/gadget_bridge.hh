#pragma once

#include "application_state.hh"
#include "gadget_bridge_protocol.hh"
#include "gadget_bridge_transport.hh"
#include "hal/i_ble_server.hh"
#include "messages.hh"
#include "pooled_thread_base.hh"
#include "post_office.hh"

/**
 * @brief Gadgetbridge, i.e., notifications, calls and navigation from the phone, and tracks to it
 *
 * Runs on the BLE job pool, after the BleConnection. Registers its characteristics with the
 * server on construction, i.e., before the server is started.
 */
class GadgetBridge : public PooledThreadBase
{
public:
    /**
     * @param track_storage the recorded tracks to sync, if any
     * @param max_line_length see GadgetBridgeTransport
     */
    GadgetBridge(hal::IBleServer& server,
                 ApplicationState& state,
                 PostOffice<MSG::AllMessages>& post_office,
                 std::optional<GadgetBridgeTracks::Storage> track_storage = std::nullopt,
                 size_t max_line_length = LineCollector::kDefaultMaxLineLength);

private:
    // From PooledThreadBase
    std::optional<milliseconds> OnActivation() final;

    GadgetBridgeProtocol m_protocol;
    GadgetBridgeTransport m_transport;
};
