#pragma once

#include "hal/i_disk_volume.hh"

#include <driver/gpio.h>
#include <driver/sdmmc_host.h>
#include <esp_vfs_fat.h>
#include <optional>
#include <sd_pwr_ctrl.h>
#include <sdmmc_cmd.h>

/**
 * @brief SD card on the SDMMC host, mounted as a FAT filesystem
 *
 * Use it with DiskVolumeHandler, which mounts it, and handles removal and re-insertion.
 */
class SdCardEsp32 final : public hal::IDiskVolume
{
public:
    struct Config
    {
        // On-chip LDO powering the card, if any (ESP32-P4)
        std::optional<int> power_ldo_channel;

        const char* mount_point {"/sdcard"};

        int slot {SDMMC_HOST_SLOT_0};
        int max_freq_khz {SDMMC_FREQ_HIGHSPEED};
        int max_files {5};

        gpio_num_t clk;
        gpio_num_t cmd;
        gpio_num_t d0;
        gpio_num_t d1 {GPIO_NUM_NC};
        gpio_num_t d2 {GPIO_NUM_NC};
        gpio_num_t d3 {GPIO_NUM_NC};

        uint8_t width {4};
        bool internal_pullup {true};

        // The SDMMC host is initialized (and owned) by someone else, e.g., esp_hosted using
        // SDIO on the other slot. Only the slot of the card is then handled here.
        bool shared_host {false};

        // Erases the card if it has no filesystem, but also if a badly seated card is misread
        bool format_if_mount_failed {false};
    };

    // Not mounted here, see Mount(). Failures (e.g., the LDO setup) are logged
    explicit SdCardEsp32(const Config& config);
    ~SdCardEsp32() final;

    SdCardEsp32(const SdCardEsp32&) = delete;
    SdCardEsp32& operator=(const SdCardEsp32&) = delete;

    // From hal::IDiskVolume
    bool Mount() final;
    void Unmount() final;
    bool IsMounted() const final;
    bool IsPresent() final;

private:
    void ReleaseSharedSlot();

    sdmmc_host_t m_host;
    sdmmc_slot_config_t m_slot_config;
    esp_vfs_fat_sdmmc_mount_config_t m_mount_config {};

    const char* m_mount_point;
    sd_pwr_ctrl_handle_t m_power_control {nullptr};
    sdmmc_card_t* m_card {nullptr};

    const bool m_shared_host;
    // Set up by an earlier Mount(), and still registered with the shared host
    bool m_shared_slot_in_use {false};
    // E.g., the LDO setup failed
    bool m_usable {true};
    // To log a missing card once, not on every retry
    bool m_failure_logged {false};
};
