#include "nvm_esp32.hh"

#include "nvm_key_name.hh"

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
    nvs_erase_key(m_handle, ToNvmKeyName(key).c_str());
}

std::optional<uint32_t>
NvmEsp32::GetUint32_t(uint32_t key)
{
    uint32_t value;
    auto err = nvs_get_u32(m_handle, ToNvmKeyName(key).c_str(), &value);
    if (err == ESP_OK)
    {
        return value;
    }

    return std::nullopt;
}

void
NvmEsp32::SetUint32_t(uint32_t key, uint32_t value)
{
    // Hope for the best and ignore the error
    nvs_set_u32(m_handle, ToNvmKeyName(key).c_str(), value);
}

std::optional<std::string>
NvmEsp32::GetString(uint32_t key)
{
    const auto name = ToNvmKeyName(key);
    size_t required_size = 0;
    auto err = nvs_get_str(m_handle, name.c_str(), nullptr, &required_size);
    if (err == ESP_OK)
    {
        std::string value(required_size, '\0');
        nvs_get_str(m_handle, name.c_str(), value.data(), &required_size);
        return value;
    }
    return std::nullopt;
}

void
NvmEsp32::SetString(uint32_t key, const std::string_view value)
{
    nvs_set_str(m_handle, ToNvmKeyName(key).c_str(), value.data());
}
