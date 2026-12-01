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
 * the object invalid. Get() is available for std::string (valid UTF-8), int64_t, uint32_t, float
 * and double (finite). Integers are stored as doubles, so exact up to 2^53.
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

    /** The objects of an array value. Other elements are left out, as is a non-array value */
    std::vector<JsonObject> GetObjects(std::string_view key) const;

private:
    JsonObject(std::shared_ptr<const cJSON> root, const cJSON* object);

    const cJSON* Find(std::string_view key) const;

    // The whole parsed document, shared with the objects from GetObjects()
    std::shared_ptr<const cJSON> m_root;
    const cJSON* m_object;
};
