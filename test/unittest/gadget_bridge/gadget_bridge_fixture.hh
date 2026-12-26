#pragma once

#include "ble_connection.hh"
#include "ble_server_stub.hh"
#include "gadget_bridge.hh"
#include "job_pool_thread.hh"
#include "mock_event_notifier.hh"
#include "test.hh"
#include "thread_fixture.hh"

// Sent on connect, after the battery status
inline constexpr auto kWeatherRequest = "{\"t\":\"weather\",\"v\":2,\"f\":false}\r\n";

/** Gadgetbridge on the BLE job pool, as on target, fed through the BLE server stub */
class Fixture : public ThreadFixture
{
public:
    explicit Fixture(std::optional<GadgetBridgeTracks::Storage> track_storage = std::nullopt)
    {
        // Like on target: the connection first, since it starts the server
        ble_pool.AttachPooledThread(std::make_unique<BleConnection>(srv, state));
        ble_pool.AttachPooledThread(
            std::make_unique<GadgetBridge>(srv, state, post_office, track_storage));
        SetThread(&ble_pool);
    }

    BleServerStub srv;
    ApplicationState state;
    PostOffice<MSG::AllMessages> post_office;

    JobPoolThread ble_pool;
};
