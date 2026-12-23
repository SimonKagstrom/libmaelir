#pragma once
#include "hal/i_nvm.hh"

#include <map>
#include <string>

class NvmHost : public hal::INvm
{
public:
    NvmHost(std::string_view file_name);

    void Commit() final;
    void EraseAll() final;
    void EraseKey(uint32_t key) final;

private:
    std::optional<uint32_t> GetUint32_t(uint32_t key) final;
    void SetUint32_t(uint32_t key, uint32_t value) final;
    std::optional<std::string> GetString(uint32_t key) final;
    void SetString(uint32_t key, const std::string_view value) final;


    const std::string m_file_name;
    std::map<uint32_t, uint32_t> m_storage_cache;
    std::map<uint32_t, std::string> m_storage_cache_string;
};
