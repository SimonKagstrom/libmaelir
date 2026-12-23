#pragma once

#include "hal/i_nvm.hh"

#include <zephyr/kvss/zms.h>

/**
 * @brief INvm on ZMS, in a flash partition of its own
 *
 * The keys are the ZMS IDs. Values are written directly, so Commit() does nothing. If the
 * partition can't be mounted (e.g., it contains something else), it's erased.
 */
class NvmZephyr final : public hal::INvm
{
public:
    /** @param flash_area_id the partition, e.g., PARTITION_ID(nvm_partition) */
    explicit NvmZephyr(uint8_t flash_area_id);

    void Commit() final;
    void EraseAll() final;
    void EraseKey(uint32_t key) final;

private:
    std::optional<uint32_t> GetUint32_t(uint32_t key) final;
    void SetUint32_t(uint32_t key, uint32_t value) final;
    std::optional<std::string> GetString(uint32_t key) final;
    void SetString(uint32_t key, const std::string_view value) final;

    bool Mount();

    zms_fs m_fs {};
    const uint8_t m_flash_area_id;
    bool m_mounted {false};
};
