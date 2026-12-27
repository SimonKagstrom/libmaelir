#pragma once

#include "ble_server_zephyr.hh"
#include "hal/i_ota_updater.hh"
#include "mutex.hh"

#include <zephyr/kernel.h>
#include <zephyr/mgmt/mcumgr/mgmt/callbacks.h>

/**
 * @brief Updates over BLE with mcumgr, e.g., from smpmgr or nRF Connect Device Manager
 *
 * mcumgr writes the image to the second slot, and MCUboot swaps it in at the reset. Without image
 * signatures anyone could upload, so mcumgr's BLE service is only there between Update() and
 * Stop(). An extra connection is then accepted, so the phone can stay connected.
 *
 * Create it before the BLE server is started, since mcumgr adds the service at boot. Only one
 * instance is supported, since the mcumgr callbacks have no context.
 */
class OtaUpdaterMcumgrZephyr : public hal::IOtaUpdater
{
public:
    explicit OtaUpdaterMcumgrZephyr(BleServerZephyr& ble_server);

    /// True until the image is confirmed, i.e., it's rolled back at the next reset
    bool ApplicationHasBeenUpdated() const final;
    /// Also starts petting the watchdog, which otherwise resets a new image which isn't confirmed
    void MarkApplicationAsValid() final;
    std::string GetInstructions() final;

    /// Doesn't block
    void Update(std::function<void(uint8_t)> progress) final;
    void Stop() final;

private:
    // In the mcumgr thread
    static mgmt_cb_return OnImageEvent(uint32_t event,
                                       mgmt_cb_return previous_status,
                                       int32_t* rc,
                                       uint16_t* group,
                                       bool* abort_more,
                                       void* data,
                                       size_t data_size);

    void ReportProgress(uint8_t progress);

    BleServerZephyr& m_ble_server;
    mgmt_callback m_image_callback {};

    // Protects the below
    os::mutex m_mutex;
    // Null when not updating
    std::function<void(uint8_t)> m_progress;
    uint8_t m_last_progress {0};
};
