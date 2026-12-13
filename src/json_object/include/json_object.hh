#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct cJSON;

/**
 * A parsed JSON object, where values are type checked when read.
 *
 * A value of another type reads as std::nullopt, like a missing one, without making the rest of
 * the object invalid. Get() is available for std::string (valid UTF-8), bool, int64_t, uint32_t,
 * float and double (finite). Integers are stored as doubles, so exact up to 2^53.
 */
class JsonObject
{
public:
    /** Parse a complete JSON object, or std::nullopt if broken or another type of value */
    static std::optional<JsonObject> Parse(std::string_view text);

    /** As Parse(std::string_view), e.g., for file contents */
    static std::optional<JsonObject> Parse(std::span<const std::byte> data);

    /** True if the key is present, whatever its value */
    bool Contains(std::string_view key) const;

    /** The value of a key, or std::nullopt if missing or of another type */
    template <typename T>
    std::optional<T> Get(std::string_view key) const;

    /**
     * The values of an array value, for the same types as Get(). Elements of other types are
     * left out, and a non-array value gives an empty vector.
     */
    template <typename T>
    std::vector<T> GetArray(std::string_view key) const;

    /**
     * The objects of an array value. Other elements are left out, as is a non-array value.
     *
     * These refer into this object, so are valid only as long as the parsed object is.
     */
    std::vector<JsonObject> GetObjects(std::string_view key) const&;
    std::vector<JsonObject> GetObjects(std::string_view key) const&& = delete;

private:
    struct Deleter
    {
        void operator()(cJSON* json) const;
    };

    JsonObject(std::unique_ptr<cJSON, Deleter> root, const cJSON* object);

    const cJSON* Find(std::string_view key) const;

    // The whole parsed document for the object from Parse(), empty for those from GetObjects()
    std::unique_ptr<cJSON, Deleter> m_root;
    const cJSON* m_object;
};
