#include "json_object.hh"

#include <algorithm>
#include <array>
#include <cJSON.h>
#include <cmath>
#include <limits>
#include <type_traits>

namespace
{

bool
IsJsonSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

// cJSON doesn't check that strings are UTF-8 (e.g., ISO-8859-1 file contents)
bool
IsValidUtf8(std::string_view s)
{
    // The smallest code point for each length, to reject overlong encodings
    constexpr auto kMinCodePoint = std::array<uint32_t, 5> {0, 0, 0x80, 0x800, 0x10000};

    for (auto i = 0uz; i < s.size();)
    {
        const auto lead = static_cast<uint8_t>(s[i]);
        auto length = 1uz;
        auto code_point = static_cast<uint32_t>(lead);

        if (lead >= 0x80)
        {
            if ((lead & 0xe0) == 0xc0)
            {
                length = 2;
                code_point = lead & 0x1f;
            }
            else if ((lead & 0xf0) == 0xe0)
            {
                length = 3;
                code_point = lead & 0x0f;
            }
            else if ((lead & 0xf8) == 0xf0)
            {
                length = 4;
                code_point = lead & 0x07;
            }
            else
            {
                return false;
            }

            if (i + length > s.size())
            {
                return false;
            }
            for (auto j = 1uz; j < length; j++)
            {
                const auto continuation = static_cast<uint8_t>(s[i + j]);
                if ((continuation & 0xc0) != 0x80)
                {
                    return false;
                }
                code_point = (code_point << 6) | (continuation & 0x3f);
            }

            if (code_point < kMinCodePoint[length] || code_point > 0x10ffff ||
                (code_point >= 0xd800 && code_point <= 0xdfff))
            {
                return false;
            }
        }

        i += length;
    }

    return true;
}

std::optional<double>
GetNumber(const cJSON* item)
{
    // strtod gives infinity for e.g., 1e999
    if (!cJSON_IsNumber(item) || !std::isfinite(item->valuedouble))
    {
        return std::nullopt;
    }

    return item->valuedouble;
}

// The value of an item, or nullopt if missing (nullptr) or of another type
template <typename T>
std::optional<T>
Convert(const cJSON* item)
{
    if constexpr (std::is_same_v<T, std::string>)
    {
        if (!cJSON_IsString(item) || !IsValidUtf8(item->valuestring))
        {
            return std::nullopt;
        }

        return item->valuestring;
    }
    else if constexpr (std::is_same_v<T, bool>)
    {
        if (!cJSON_IsBool(item))
        {
            return std::nullopt;
        }

        return cJSON_IsTrue(item);
    }
    else if constexpr (std::is_same_v<T, double>)
    {
        return GetNumber(item);
    }
    else if constexpr (std::is_same_v<T, float>)
    {
        // Also finite as a float, i.e., not e.g., 1e39
        const auto value = GetNumber(item).transform([](auto v) { return static_cast<float>(v); });
        if (!value || !std::isfinite(*value))
        {
            return std::nullopt;
        }

        return value;
    }
    else
    {
        static_assert(std::is_integral_v<T>);

        // Whole numbers in range. The maximum + 1 is exact as a double, unlike the maximum
        const auto value = GetNumber(item);
        if (!value || std::trunc(*value) != *value ||
            *value < static_cast<double>(std::numeric_limits<T>::min()) ||
            *value >= static_cast<double>(std::numeric_limits<T>::max()) + 1.0)
        {
            return std::nullopt;
        }

        return static_cast<T>(*value);
    }
}

} // namespace

void
JsonObject::Deleter::operator()(cJSON* json) const
{
    cJSON_Delete(json);
}

JsonObject::JsonObject(std::unique_ptr<cJSON, Deleter> root, const cJSON* object)
    : m_root(std::move(root))
    , m_object(object)
{
}

std::optional<JsonObject>
JsonObject::Parse(std::string_view text)
{
    const char* end = nullptr;
    auto root = cJSON_ParseWithLengthOpts(text.data(), text.size(), &end, false);
    if (!root)
    {
        return std::nullopt;
    }

    auto owner = std::unique_ptr<cJSON, Deleter>(root);

    // Only whitespace after the object
    if (!cJSON_IsObject(root) || !std::ranges::all_of(text.substr(end - text.data()), IsJsonSpace))
    {
        return std::nullopt;
    }

    return JsonObject(std::move(owner), root);
}

std::optional<JsonObject>
JsonObject::Parse(std::span<const std::byte> data)
{
    return Parse(std::string_view(reinterpret_cast<const char*>(data.data()), data.size()));
}

bool
JsonObject::Contains(std::string_view key) const
{
    return Find(key) != nullptr;
}

template <typename T>
std::optional<T>
JsonObject::Get(std::string_view key) const
{
    return Convert<T>(Find(key));
}

template <typename T>
std::vector<T>
JsonObject::GetArray(std::string_view key) const
{
    std::vector<T> out;

    const auto array = Find(key);
    if (!cJSON_IsArray(array))
    {
        return out;
    }

    for (auto element = array->child; element; element = element->next)
    {
        if (auto value = Convert<T>(element))
        {
            out.push_back(std::move(*value));
        }
    }

    return out;
}

std::vector<JsonObject>
JsonObject::GetObjects(std::string_view key) const&
{
    std::vector<JsonObject> out;

    const auto array = Find(key);
    if (!cJSON_IsArray(array))
    {
        return out;
    }

    for (auto element = array->child; element; element = element->next)
    {
        if (cJSON_IsObject(element))
        {
            out.push_back(JsonObject(nullptr, element));
        }
    }

    return out;
}

const cJSON*
JsonObject::Find(std::string_view key) const
{
    // Like cJSON_GetObjectItemCaseSensitive, but without a null terminated key
    for (auto item = m_object->child; item; item = item->next)
    {
        if (item->string && key == item->string)
        {
            return item;
        }
    }

    return nullptr;
}

template std::optional<std::string> JsonObject::Get(std::string_view) const;
template std::optional<bool> JsonObject::Get(std::string_view) const;
template std::optional<int64_t> JsonObject::Get(std::string_view) const;
template std::optional<uint32_t> JsonObject::Get(std::string_view) const;
template std::optional<float> JsonObject::Get(std::string_view) const;
template std::optional<double> JsonObject::Get(std::string_view) const;

template std::vector<std::string> JsonObject::GetArray(std::string_view) const;
template std::vector<bool> JsonObject::GetArray(std::string_view) const;
template std::vector<int64_t> JsonObject::GetArray(std::string_view) const;
template std::vector<uint32_t> JsonObject::GetArray(std::string_view) const;
template std::vector<float> JsonObject::GetArray(std::string_view) const;
template std::vector<double> JsonObject::GetArray(std::string_view) const;
