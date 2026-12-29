#include "ota_updater_mcumgr_zephyr.hh"

#include "debug_assert.hh"

#include <bootutil/bootutil_public.h>
#include <cstdio>
#include <mutex>
#include <utility>
#include <zephyr/dfu/mcuboot.h>
#include <zephyr/mgmt/mcumgr/grp/img_mgmt/img_mgmt.h>
#include <zephyr/mgmt/mcumgr/transport/smp_bt.h>
#include <zephyr/storage/flash_map.h>

namespace
{

OtaUpdaterMcumgrZephyr* g_instance;

} // namespace

OtaUpdaterMcumgrZephyr::OtaUpdaterMcumgrZephyr(BleServerZephyr& ble_server)
    : m_ble_server(ble_server)
{
    debug_assert(g_instance == nullptr && "only one OtaUpdaterMcumgrZephyr is supported");
    g_instance = this;

    // Added by mcumgr at boot
    if (auto err = smp_bt_unregister(); err != 0)
    {
        printf("OTA: Removing the service failed: %d\n", err);
    }

    m_image_callback.callback = OnImageEvent;
    // Events of the same group can be combined
    m_image_callback.event_id = MGMT_EVT_OP_IMG_MGMT_DFU_CHUNK | MGMT_EVT_OP_IMG_MGMT_DFU_PENDING;
    mgmt_callback_register(&m_image_callback);
}

bool
OtaUpdaterMcumgrZephyr::ApplicationHasBeenUpdated() const
{
    boot_swap_state state;

    if (boot_read_swap_state_by_id(PARTITION_ID(slot0_partition), &state) != 0)
    {
        return false;
    }

    // Not boot_is_img_confirmed(), which is also false when there's something else at the end of the
    // slot, e.g., what was there before the application was flashed with a debugger. That isn't
    // rolled back, and can't be confirmed either
    return state.magic == BOOT_MAGIC_GOOD && state.image_ok != BOOT_FLAG_SET;
}

void
OtaUpdaterMcumgrZephyr::MarkApplicationAsValid()
{
    if (auto err = boot_write_img_confirmed(); err != 0)
    {
        printf("OTA: Confirming the image failed: %d\n", err);
        return;
    }

    printf("OTA: The new image is confirmed\n");
}

std::string
OtaUpdaterMcumgrZephyr::GetInstructions()
{
    return "Connect to " + m_ble_server.GetDeviceName() + "\n" + m_ble_server.GetAddress() +
           "\nwith nRF Connect Device Manager and send the new firmware";
}

void
OtaUpdaterMcumgrZephyr::Update(std::function<void(uint8_t)> progress)
{
    {
        std::scoped_lock lock(m_mutex);
        m_progress = std::move(progress);
        m_last_progress = 0;
    }

    if (auto err = smp_bt_register(); err != 0)
    {
        printf("OTA: Adding the service failed: %d\n", err);
    }
    m_ble_server.SetExtraConnectionAllowed(true);
}

void
OtaUpdaterMcumgrZephyr::Stop()
{
    m_ble_server.SetExtraConnectionAllowed(false);
    if (auto err = smp_bt_unregister(); err != 0)
    {
        printf("OTA: Removing the service failed: %d\n", err);
    }

    std::scoped_lock lock(m_mutex);
    m_progress = nullptr;
}

mgmt_cb_return
OtaUpdaterMcumgrZephyr::OnImageEvent(
    uint32_t event, mgmt_cb_return, int32_t* rc, uint16_t*, bool*, void* data, size_t)
{
    if (event == MGMT_EVT_OP_IMG_MGMT_DFU_PENDING)
    {
        printf("OTA: Uploaded\n");
        g_instance->ReportProgress(100);
        return MGMT_CB_OK;
    }

    {
        std::scoped_lock lock(g_instance->m_mutex);
        if (!g_instance->m_progress)
        {
            // Stopped while a request was being handled
            *rc = MGMT_ERR_EACCESSDENIED;
            return MGMT_CB_ERROR_RC;
        }
    }

    // Before the chunk is written, so 100% is reported when it's all done
    const auto& check = *static_cast<const img_mgmt_upload_check*>(data);
    const auto size = static_cast<uint32_t>(check.action->size);
    if (size != 0)
    {
        // An image is less than 1 MB, so this doesn't overflow
        g_instance->ReportProgress(static_cast<uint32_t>(check.req->off) * 100 / size);
    }

    return MGMT_CB_OK;
}

void
OtaUpdaterMcumgrZephyr::ReportProgress(uint8_t progress)
{
    std::scoped_lock lock(m_mutex);
    // Only changes, since there are thousands of chunks
    if (m_progress && progress != m_last_progress)
    {
        m_last_progress = progress;
        m_progress(progress);
    }
}
