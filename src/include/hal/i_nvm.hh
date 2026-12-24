#pragma once

#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace hal
{

/**
 * @brief Non-volatile storage of small values, by key
 *
 * The keys are numbers, e.g., the kNameHash of a persistent application state parameter, or a
 * character ('M') for short keys
 *
 * Implementations store blobs, and the values are stored as:
 * - Up to 4 bytes (bool, enums, uint32_t, ...): 4 bytes, as a uint32_t
 * - Strings: the characters, and a terminating NUL
 * - Other trivially copyable types (structs): their bytes. They're only read back with the same
 *   size, so a changed struct reads as missing
 */
class INvm
{
public:
    virtual ~INvm() = default;

    template <typename T>
    std::optional<T> Get(uint32_t key)
    {
        if constexpr (std::is_same_v<T, std::string>)
        {
            return GetString(key);
        }
        else if constexpr (sizeof(T) <= sizeof(uint32_t))
        {
            static_assert(std::is_trivially_copyable_v<T>,
                          "T must be trivially copyable for INvm::Get");

            if (auto raw = GetExactly<uint32_t>(key); raw)
            {
                T value = {};

                memcpy(&value, &*raw, sizeof(T));

                return value;
            }

            return std::nullopt;
        }
        else
        {
            return GetExactly<T>(key);
        }
    }

    template <typename T>
    void Set(uint32_t key, const T& value)
    {
        if constexpr (std::is_same_v<T, std::string>)
        {
            SetString(key, value);
        }
        else if constexpr (sizeof(T) <= sizeof(uint32_t))
        {
            static_assert(std::is_trivially_copyable_v<T>,
                          "T must be trivially copyable for INvm::Set");

            uint32_t raw = 0;

            memcpy(&raw, &value, sizeof(T));

            SetExactly(key, raw);
        }
        else
        {
            SetExactly(key, value);
        }
    }

    /** Make the written values persistent. Some implementations write directly, and do nothing */
    virtual void Commit() = 0;

    virtual void EraseAll() = 0;

    virtual void EraseKey(uint32_t key) = 0;

protected:
    /**
     * @brief Read the value of a key
     *
     * @param data where to read it, or empty to only get the size
     *
     * @return the size of the value, or nullopt if there is none. It's only read if it fits in
     * @a data
     */
    virtual std::optional<size_t> GetBlob(uint32_t key, std::span<uint8_t> data) = 0;

    /** Store the value of a key, which isn't empty */
    virtual void SetBlob(uint32_t key, std::span<const uint8_t> data) = 0;

private:
    template <typename T>
    std::optional<T> GetExactly(uint32_t key)
    {
        static_assert(std::is_trivially_copyable_v<T>, "T must be trivially copyable for INvm");

        T value;
        if (GetBlob(key, std::span(reinterpret_cast<uint8_t*>(&value), sizeof(T))) == sizeof(T))
        {
            return value;
        }

        return std::nullopt;
    }

    template <typename T>
    void SetExactly(uint32_t key, const T& value)
    {
        static_assert(std::is_trivially_copyable_v<T>, "T must be trivially copyable for INvm");

        SetBlob(key, std::span(reinterpret_cast<const uint8_t*>(&value), sizeof(T)));
    }

    std::optional<std::string> GetString(uint32_t key)
    {
        const auto size = GetBlob(key, {});
        if (!size || *size == 0)
        {
            return std::nullopt;
        }

        std::string value(*size, '\0');
        if (GetBlob(key, std::span(reinterpret_cast<uint8_t*>(value.data()), value.size())) !=
            value.size())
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

    void SetString(uint32_t key, std::string_view value)
    {
        // With the NUL, so that empty strings aren't empty values
        std::string terminated(value);

        SetBlob(
            key,
            std::span(reinterpret_cast<const uint8_t*>(terminated.c_str()), terminated.size() + 1));
    }
};

} // namespace hal
