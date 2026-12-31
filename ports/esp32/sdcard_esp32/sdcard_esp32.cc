#include "sdcard_esp32.hh"

#include <esp_log.h>
#include <soc/soc_caps.h>

#if SOC_GP_LDO_SUPPORTED
#include <sd_pwr_ctrl_by_on_chip_ldo.h>
#endif

namespace
{

constexpr auto kTag = "sdcard";

} // namespace

SdCardEsp32::SdCardEsp32(const Config& config)
    : m_host(SDMMC_HOST_DEFAULT())
    , m_slot_config(SDMMC_SLOT_CONFIG_DEFAULT())
    , m_mount_point(config.mount_point)
    , m_shared_host(config.shared_host)
{
    m_host.slot = config.slot;
    m_host.max_freq_khz = config.max_freq_khz;

    if (config.shared_host)
    {
        // See https://github.com/espressif/esp-hosted-mcu/blob/main/examples/host_sdcard_with_hosted
        m_host.init = []() { return ESP_OK; };
        // Called on unmount, and when a mount fails. The slot is kept until the next Mount()
        // instead: Without it, the SDMMC interrupt handler can drop SDIO interrupts for the
        // other slot, which hangs esp_hosted.
        m_host.deinit_p = [](int) { return ESP_OK; };
    }

    if (config.power_ldo_channel)
    {
#if SOC_GP_LDO_SUPPORTED
        sd_pwr_ctrl_ldo_config_t ldo_config {};
        ldo_config.ldo_chan_id = *config.power_ldo_channel;

        auto err = sd_pwr_ctrl_new_on_chip_ldo(&ldo_config, &m_power_control);
        if (err != ESP_OK)
        {
            ESP_LOGE(
                kTag, "Failed to create the on-chip LDO power control: %s", esp_err_to_name(err));
            m_usable = false;
            return;
        }
        m_host.pwr_ctrl_handle = m_power_control;
#else
        ESP_LOGE(kTag, "On-chip LDO power control is not supported on this chip");
        m_usable = false;
        return;
#endif
    }

    m_slot_config.width = config.width;
    m_slot_config.clk = config.clk;
    m_slot_config.cmd = config.cmd;
    m_slot_config.d0 = config.d0;
    m_slot_config.d1 = config.d1;
    m_slot_config.d2 = config.d2;
    m_slot_config.d3 = config.d3;
    if (config.internal_pullup)
    {
        m_slot_config.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    }
    else
    {
        m_slot_config.flags &= ~SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    }

    m_mount_config.format_if_mount_failed = config.format_if_mount_failed;
    m_mount_config.max_files = config.max_files;
    m_mount_config.allocation_unit_size = 16 * 1024;
    // File operations fail, instead of using stale data, when the card has been removed
    m_mount_config.disk_status_check_enable = true;
    m_mount_config.use_one_fat = false;
}

SdCardEsp32::~SdCardEsp32()
{
    Unmount();
    ReleaseSharedSlot();
#if SOC_GP_LDO_SUPPORTED
    if (m_power_control)
    {
        sd_pwr_ctrl_del_on_chip_ldo(m_power_control);
    }
#endif
}

bool
SdCardEsp32::Mount()
{
    if (m_card || !m_usable)
    {
        return m_card != nullptr;
    }

    // Set up again by the mount, since a new card starts with a 1-bit bus and a low frequency
    ReleaseSharedSlot();

    auto err =
        esp_vfs_fat_sdmmc_mount(m_mount_point, &m_host, &m_slot_config, &m_mount_config, &m_card);
    m_shared_slot_in_use = m_shared_host;
    if (err != ESP_OK)
    {
        m_card = nullptr;
        if (!m_failure_logged)
        {
            ESP_LOGW(
                kTag, "No usable SD card: %s. Retrying in the background", esp_err_to_name(err));
            m_failure_logged = true;
        }

        return false;
    }

    m_failure_logged = false;
    ESP_LOGI(kTag, "SD card mounted at %s", m_mount_point);
    sdmmc_card_print_info(stdout, m_card);

    return true;
}

void
SdCardEsp32::Unmount()
{
    if (m_card)
    {
        esp_vfs_fat_sdcard_unmount(m_mount_point, m_card);
        m_card = nullptr;
        ESP_LOGI(kTag, "SD card unmounted");
    }
}

void
SdCardEsp32::ReleaseSharedSlot()
{
    if (m_shared_slot_in_use)
    {
        // Only this slot, the host is kept as long as the other one is in use
        sdmmc_host_deinit_slot(m_host.slot);
        m_shared_slot_in_use = false;
    }
}

bool
SdCardEsp32::IsMounted() const
{
    return m_card != nullptr;
}

bool
SdCardEsp32::IsPresent()
{
    // A status command (CMD13), which fails if the card has been removed. Also when it has been
    // re-inserted, since it then needs to be initialized again
    return m_card && sdmmc_get_status(m_card) == ESP_OK;
}
