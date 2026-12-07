#pragma once

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace s2m_advertsystem
{

/// Lightweight immutable/mutable JSON DOM node with deterministic sorted object keys.
class JsonValue
{
public:
    enum class Type : uint8_t
    {
        Null = 0,
        Bool,
        Number,
        String,
        Array,
        Object
    };

    enum class NumberKind : uint8_t
    {
        None = 0,
        Int64,
        UInt64,
        Double
    };

    using Array = std::vector<JsonValue>;
    using Object = std::map<std::string, JsonValue, std::less<>>;

    JsonValue() = default;
    JsonValue(std::nullptr_t) {}
    JsonValue(bool b) : m_type(Type::Bool), m_bool(b) {}

    template <typename T>
        requires(std::is_integral_v<T> && !std::is_same_v<std::remove_cv_t<T>, bool>)
    JsonValue(T i)
        : m_type(Type::Number),
          m_number(static_cast<double>(i))
    {
        if constexpr (std::is_signed_v<T>)
        {
            m_numberKind = NumberKind::Int64;
            m_int = static_cast<int64_t>(i);
        }
        else
        {
            m_numberKind = NumberKind::UInt64;
            m_uint = static_cast<uint64_t>(i);
        }
    }

    JsonValue(double d)
        : m_type(Type::Number),
          m_numberKind(NumberKind::Double),
          m_number(d)
    {
    }
    JsonValue(float f)
        : m_type(Type::Number),
          m_numberKind(NumberKind::Double),
          m_number(static_cast<double>(f))
    {
    }
    JsonValue(const char* s) : m_type(Type::String), m_string(s ? s : "") {}
    JsonValue(std::string s) : m_type(Type::String), m_string(std::move(s)) {}
    JsonValue(std::string_view s) : m_type(Type::String), m_string(s) {}
    JsonValue(Array arr) : m_type(Type::Array), m_array(std::move(arr)) {}
    JsonValue(Object obj) : m_type(Type::Object), m_object(std::move(obj)) {}

    static JsonValue MakeArray() { return JsonValue(Array{}); }
    static JsonValue MakeObject() { return JsonValue(Object{}); }
    static const JsonValue& NullValue()
    {
        static const JsonValue kNull;
        return kNull;
    }

    Type GetType() const { return m_type; }
    NumberKind GetNumberKind() const { return m_numberKind; }

    bool IsNull() const { return m_type == Type::Null; }
    bool IsBool() const { return m_type == Type::Bool; }
    bool IsNumber() const { return m_type == Type::Number; }
    bool IsInteger() const { return m_type == Type::Number && (m_numberKind == NumberKind::Int64 || m_numberKind == NumberKind::UInt64); }
    bool IsString() const { return m_type == Type::String; }
    bool IsArray() const { return m_type == Type::Array; }
    bool IsObject() const { return m_type == Type::Object; }

    bool AsBool(bool def = false) const { return IsBool() ? m_bool : def; }

    double AsDouble(double def = 0.0) const { return IsNumber() ? m_number : def; }

    float AsFloat(float def = 0.0f) const { return IsNumber() ? static_cast<float>(m_number) : def; }

    int AsInt(int def = 0) const
    {
        if (!IsNumber())
            return def;
        if (m_numberKind == NumberKind::Int64)
            return static_cast<int>(m_int);
        if (m_numberKind == NumberKind::UInt64)
            return static_cast<int>(m_uint);
        if (!std::isfinite(m_number) ||
            m_number < static_cast<double>(std::numeric_limits<int>::min()) ||
            m_number > static_cast<double>(std::numeric_limits<int>::max()))
        {
            return def;
        }
        return static_cast<int>(m_number);
    }

    int64_t AsInt64(int64_t def = 0) const
    {
        if (!IsNumber())
            return def;
        if (m_numberKind == NumberKind::Int64)
            return m_int;
        if (m_numberKind == NumberKind::UInt64)
            return static_cast<int64_t>(m_uint);
        constexpr double kMinInt64AsDouble = -9223372036854775808.0; // -2^63 (exact)
        constexpr double kMaxInt64Bound = 9223372036854775808.0;     // +2^63 (exact, exclusive)
        if (!std::isfinite(m_number) || m_number < kMinInt64AsDouble || m_number >= kMaxInt64Bound)
            return def;
        return static_cast<int64_t>(m_number);
    }

    uint64_t AsUInt64(uint64_t def = 0) const
    {
        if (IsNumber())
        {
            if (m_numberKind == NumberKind::UInt64)
                return m_uint;
            if (m_numberKind == NumberKind::Int64 && m_int >= 0)
                return static_cast<uint64_t>(m_int);
            if (m_numberKind == NumberKind::Double)
            {
                constexpr double kMaxUInt64Bound = 18446744073709551616.0; // 2^64 (exact, exclusive)
                if (std::isfinite(m_number) && m_number >= 0.0 && m_number < kMaxUInt64Bound)
                    return static_cast<uint64_t>(m_number);
            }
            return def;
        }
        if (IsString() && !m_string.empty())
        {
            uint64_t val = 0;
            const char* begin = m_string.data();
            const char* end = begin + m_string.size();
            auto [ptr, ec] = std::from_chars(begin, end, val);
            if (ec == std::errc() && ptr == end)
                return val;
        }
        return def;
    }

    const std::string& AsString() const { return m_string; }
    std::string AsStringOr(std::string_view def) const { return IsString() ? m_string : std::string(def); }

    const Array& AsArray() const { return m_array; }
    Array& AsArrayMut()
    {
        m_type = Type::Array;
        return m_array;
    }

    const Object& AsObject() const { return m_object; }
    Object& AsObjectMut()
    {
        m_type = Type::Object;
        return m_object;
    }

    bool Contains(std::string_view key) const { return Find(key) != nullptr; }

    const JsonValue* Find(std::string_view key) const
    {
        if (!IsObject())
            return nullptr;
        auto it = m_object.find(key);
        return it != m_object.end() ? &it->second : nullptr;
    }

    /// Returns child value by key, or a static Null JsonValue if missing/non-object.
    const JsonValue& Get(std::string_view key) const
    {
        const JsonValue* found = Find(key);
        return found ? *found : NullValue();
    }

    void Set(std::string key, JsonValue val)
    {
        m_type = Type::Object;
        m_object[std::move(key)] = std::move(val);
    }

    void Push(JsonValue val)
    {
        m_type = Type::Array;
        m_array.push_back(std::move(val));
    }

    bool GetBool(std::string_view key, bool def = false) const
    {
        const JsonValue* v = Find(key);
        return v ? v->AsBool(def) : def;
    }

    int GetInt(std::string_view key, int def = 0) const
    {
        const JsonValue* v = Find(key);
        return v ? v->AsInt(def) : def;
    }

    int64_t GetInt64(std::string_view key, int64_t def = 0) const
    {
        const JsonValue* v = Find(key);
        return v ? v->AsInt64(def) : def;
    }

    uint64_t GetUInt64(std::string_view key, uint64_t def = 0) const
    {
        const JsonValue* v = Find(key);
        return v ? v->AsUInt64(def) : def;
    }

    float GetFloat(std::string_view key, float def = 0.0f) const
    {
        const JsonValue* v = Find(key);
        return v ? v->AsFloat(def) : def;
    }

    double GetDouble(std::string_view key, double def = 0.0) const
    {
        const JsonValue* v = Find(key);
        return v ? v->AsDouble(def) : def;
    }

    std::string GetString(std::string_view key, std::string_view def = "") const
    {
        const JsonValue* v = Find(key);
        return v ? v->AsStringOr(def) : std::string(def);
    }

private:
    Type m_type = Type::Null;
    bool m_bool = false;
    NumberKind m_numberKind = NumberKind::None;
    int64_t m_int = 0;
    uint64_t m_uint = 0;
    double m_number = 0.0;
    std::string m_string;
    Array m_array;
    Object m_object;
};

/// Self-contained RFC 8259 JSON parser and deterministic serializer.
class MiniJson
{
public:
    static JsonValue Parse(std::string_view input, std::string* outError = nullptr);
    static bool Parse(std::string_view input, JsonValue& outValue, std::string* outError = nullptr);
    static std::string Stringify(const JsonValue& value, bool pretty = true);
};

} // namespace s2m_advertsystem
