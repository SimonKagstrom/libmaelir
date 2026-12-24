#pragma once
#include "hal/i_nvm.hh"

#include <map>
#include <string>
#include <vector>

/**
 * @brief INvm in a text file, with name:value lines (see ToNvmKeyName())
 *
 * The values are numbers (4 bytes), strings (with the NUL), or hex after a '#' (the rest)
 */
class NvmHost : public hal::INvm
{
public:
    NvmHost(std::string_view file_name);

    void Commit() final;
    void EraseAll() final;
    void EraseKey(uint32_t key) final;

private:
    std::optional<size_t> GetBlob(uint32_t key, std::span<uint8_t> data) final;
    void SetBlob(uint32_t key, std::span<const uint8_t> data) final;

    const std::string m_file_name;
    std::map<uint32_t, std::vector<uint8_t>> m_storage_cache;
};
