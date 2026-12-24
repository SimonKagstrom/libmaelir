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
    std::optional<size_t> GetBlob(uint32_t key, std::span<uint8_t> data) final;
    void SetBlob(uint32_t key, std::span<const uint8_t> data) final;
    // From before everything was stored as blobs
    std::optional<size_t> GetLegacy(const char* name, std::span<uint8_t> data);
    esp_err_t Open();

    nvs_handle_t m_handle;
};
