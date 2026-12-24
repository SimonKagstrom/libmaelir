#include "nvm_esp32.hh"

#include "nvm_key_name.hh"

#include <cstring>
#include <nvs_flash.h>

// NVS stores by strings, so the keys are stored by their names (see ToNvmKeyName())

NvmEsp32::NvmEsp32()
{
    auto err = Open();
    if (err == ESP_ERR_NVS_NOT_INITIALIZED)
    {
        err = nvs_flash_init();
        if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
        {
            ESP_ERROR_CHECK(nvs_flash_erase());
            nvs_flash_init();
        }

        err = Open();
    }
    assert(err == ESP_OK);
}

esp_err_t
NvmEsp32::Open()
{
    return nvs_open("storage", NVS_READWRITE, &m_handle);
}

void
NvmEsp32::Commit()
{
    nvs_commit(m_handle);
}

void
NvmEsp32::EraseAll()
{
    nvs_erase_all(m_handle);
}

void
NvmEsp32::EraseKey(uint32_t key)
{
    // Until none is left, since a legacy value can be there along with the blob
    const auto name = ToNvmKeyName(key);
    while (nvs_erase_key(m_handle, name.c_str()) == ESP_OK)
    {
    }
}

std::optional<size_t>
NvmEsp32::GetBlob(uint32_t key, std::span<uint8_t> data)
{
    const auto name = ToNvmKeyName(key);

    size_t size = 0;
    if (nvs_get_blob(m_handle, name.c_str(), nullptr, &size) != ESP_OK)
    {
        return GetLegacy(name.c_str(), data);
    }

    if (size <= data.size() && nvs_get_blob(m_handle, name.c_str(), data.data(), &size) != ESP_OK)
    {
        return std::nullopt;
    }

    return size;
}

std::optional<size_t>
NvmEsp32::GetLegacy(const char* name, std::span<uint8_t> data)
{
    // As INvm stores them: 4 bytes, and strings with the NUL
    uint32_t value;
    if (nvs_get_u32(m_handle, name, &value) == ESP_OK)
    {
        if (data.size() >= sizeof(value))
        {
            memcpy(data.data(), &value, sizeof(value));
        }

        return sizeof(value);
    }

    size_t size = 0;
    if (nvs_get_str(m_handle, name, nullptr, &size) != ESP_OK)
    {
        return std::nullopt;
    }
    if (size <= data.size() &&
        nvs_get_str(m_handle, name, reinterpret_cast<char*>(data.data()), &size) != ESP_OK)
    {
        return std::nullopt;
    }

    return size;
}

void
NvmEsp32::SetBlob(uint32_t key, std::span<const uint8_t> data)
{
    // Hope for the best and ignore the error. A legacy value with the key is shadowed by this
    nvs_set_blob(m_handle, ToNvmKeyName(key).c_str(), data.data(), data.size());
}
