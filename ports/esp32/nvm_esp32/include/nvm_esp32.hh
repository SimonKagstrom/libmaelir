#pragma once

#include "hal/i_nvm.hh"

#include <nvs.h>

class NvmEsp32 : public hal::INvm
{
public:
    NvmEsp32();

    void Commit() final;
    void EraseAll() final;
    void EraseKey(uint32_t key) final;

private:
    std::optional<uint32_t> GetUint32_t(uint32_t key) final;
    void SetUint32_t(uint32_t key, uint32_t value) final;
    std::optional<std::string> GetString(uint32_t key) final;
    void SetString(uint32_t key, const std::string_view value) final;
    esp_err_t Open();

    nvs_handle_t m_handle;
};
