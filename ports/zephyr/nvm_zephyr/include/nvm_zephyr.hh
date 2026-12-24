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
    std::optional<size_t> GetBlob(uint32_t key, std::span<uint8_t> data) final;
    void SetBlob(uint32_t key, std::span<const uint8_t> data) final;

    bool Mount();

    zms_fs m_fs {};
    const uint8_t m_flash_area_id;
    bool m_mounted {false};
};
