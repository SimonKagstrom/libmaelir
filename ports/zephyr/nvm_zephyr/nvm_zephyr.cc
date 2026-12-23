#include "nvm_zephyr.hh"

#include <zephyr/storage/flash_map.h>

static_assert(sizeof(zms_id_t) >= sizeof(uint32_t), "zms_id_t must be at least 32 bits");

NvmZephyr::NvmZephyr(uint8_t flash_area_id)
    : m_flash_area_id(flash_area_id)
{
    m_mounted = Mount();
}

bool
NvmZephyr::Mount()
{
    const flash_area* area = nullptr;
    if (flash_area_open(m_flash_area_id, &area) != 0)
    {
        return false;
    }

    // The sectors are the flash pages. Only the first is wanted, so -ENOMEM is expected
    flash_sector sector {};
    uint32_t count = 1;
    auto rc = flash_area_get_sectors(m_flash_area_id, &count, &sector);

    m_fs.flash_device = area->fa_dev;
    m_fs.offset = area->fa_off;
    const auto size = area->fa_size;
    flash_area_close(area);

    if ((rc != 0 && rc != -ENOMEM) || sector.fs_size == 0)
    {
        return false;
    }

    m_fs.sector_size = sector.fs_size;
    m_fs.sector_count = size / sector.fs_size;

    return zms_mount_force(&m_fs) == 0;
}

void
NvmZephyr::Commit()
{
    // Written directly
}

void
NvmZephyr::EraseAll()
{
    if (m_mounted && zms_clear(&m_fs) == 0)
    {
        // Needed after clearing
        m_mounted = zms_mount(&m_fs) == 0;
    }
}

void
NvmZephyr::EraseKey(uint32_t key)
{
    if (m_mounted)
    {
        zms_delete(&m_fs, key);
    }
}

std::optional<uint32_t>
NvmZephyr::GetUint32_t(uint32_t key)
{
    uint32_t value = 0;

    if (m_mounted && zms_read(&m_fs, key, &value, sizeof(value)) == sizeof(value))
    {
        return value;
    }

    return std::nullopt;
}

void
NvmZephyr::SetUint32_t(uint32_t key, uint32_t value)
{
    if (m_mounted)
    {
        // As in the other implementations, errors (e.g., a full partition) are ignored
        zms_write(&m_fs, key, &value, sizeof(value));
    }
}

std::optional<std::string>
NvmZephyr::GetString(uint32_t key)
{
    if (!m_mounted)
    {
        return std::nullopt;
    }

    const auto length = zms_get_data_length(&m_fs, key);
    if (length <= 0)
    {
        return std::nullopt;
    }

    std::string value(length, '\0');
    if (zms_read(&m_fs, key, value.data(), value.size()) != length)
    {
        return std::nullopt;
    }

    // Stored with the terminating NUL, see SetString()
    if (value.back() == '\0')
    {
        value.pop_back();
    }

    return value;
}

void
NvmZephyr::SetString(uint32_t key, const std::string_view value)
{
    if (m_mounted)
    {
        // With the NUL, since an empty write deletes the entry
        const std::string terminated(value);

        zms_write(&m_fs, key, terminated.c_str(), terminated.size() + 1);
    }
}
