#pragma once

#include <concepts>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

/**
 * Build a single-line JSON object, e.g.,
 *
 *   JsonWriter().Add("t", "status").Add("bat", 76).ToString() -> {"t":"status","bat":76}
 */
class JsonWriter
{
public:
    /** Add a string, which is escaped */
    JsonWriter& Add(std::string_view key, std::string_view value);

    JsonWriter& Add(std::string_view key, const char* value)
    {
        return Add(key, std::string_view(value));
    }

    JsonWriter& Add(std::string_view key, bool value);

    template <std::integral T>
        requires(!std::same_as<T, bool>)
    JsonWriter& Add(std::string_view key, T value)
    {
        return AddInteger(key, static_cast<int64_t>(value));
    }

    /** Add an array of integers */
    JsonWriter& Add(std::string_view key, std::span<const int64_t> values);

    /** Add an array of strings, which are escaped */
    JsonWriter& Add(std::string_view key, std::span<const std::string> values);

    /** The object */
    std::string ToString() const;

private:
    JsonWriter& AddInteger(std::string_view key, int64_t value);
    void AddKey(std::string_view key);

    std::string m_members;
};
