#include "core/mini_json.h"

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace s2m_advertsystem
{

namespace
{

constexpr int kMaxJsonDepth = 128;

class Parser
{
public:
    explicit Parser(std::string_view src) : m_src(src) {}

    bool ParseRoot(JsonValue& out, std::string* err)
    {
        out = JsonValue{};

        // Strip UTF-8 BOM if present
        if (m_src.size() >= 3 &&
            static_cast<unsigned char>(m_src[0]) == 0xEF &&
            static_cast<unsigned char>(m_src[1]) == 0xBB &&
            static_cast<unsigned char>(m_src[2]) == 0xBF)
        {
            m_pos = 3;
        }

        SkipWs();
        if (!ParseValue(out, 0))
        {
            out = JsonValue{};
            if (err)
                *err = m_error.empty() ? "Invalid JSON" : m_error;
            return false;
        }
        SkipWs();
        if (m_pos < m_src.size())
        {
            out = JsonValue{};
            if (err)
                *err = "Trailing characters after JSON root";
            return false;
        }
        if (err)
            err->clear();
        return true;
    }

private:
    void SkipWs()
    {
        while (m_pos < m_src.size())
        {
            const unsigned char c = static_cast<unsigned char>(m_src[m_pos]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                ++m_pos;
            else
                break;
        }
    }

    bool Fail(std::string msg)
    {
        if (m_error.empty())
            m_error = std::move(msg);
        return false;
    }

    bool ParseValue(JsonValue& out, int depth)
    {
        if (depth > kMaxJsonDepth)
            return Fail("Maximum JSON nesting depth exceeded");

        SkipWs();
        if (m_pos >= m_src.size())
            return Fail("Unexpected end of JSON");

        const char c = m_src[m_pos];
        if (c == '{')
            return ParseObject(out, depth);
        if (c == '[')
            return ParseArray(out, depth);
        if (c == '"')
        {
            std::string s;
            if (!ParseString(s))
                return false;
            out = JsonValue(std::move(s));
            return true;
        }
        if (c == 't')
            return MatchLiteral("true", JsonValue(true), out);
        if (c == 'f')
            return MatchLiteral("false", JsonValue(false), out);
        if (c == 'n')
            return MatchLiteral("null", JsonValue(nullptr), out);
        if (c == '-' || (c >= '0' && c <= '9'))
            return ParseNumber(out);

        return Fail(std::string("Unexpected character: ") + c);
    }

    bool MatchLiteral(std::string_view lit, JsonValue val, JsonValue& out)
    {
        if (m_src.substr(m_pos, lit.size()) != lit)
            return Fail("Invalid literal");
        m_pos += lit.size();
        out = std::move(val);
        return true;
    }

    static bool AppendUtf8(uint32_t cp, std::string& dst)
    {
        if (cp <= 0x7F)
        {
            dst.push_back(static_cast<char>(cp));
            return true;
        }
        if (cp <= 0x7FF)
        {
            dst.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            return true;
        }
        if (cp <= 0xFFFF)
        {
            dst.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            dst.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            return true;
        }
        if (cp <= 0x10FFFF)
        {
            dst.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            dst.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            dst.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            return true;
        }
        return false;
    }

    bool ParseHex4(uint32_t& out)
    {
        if (m_pos + 4 > m_src.size())
            return false;
        uint32_t val = 0;
        for (int i = 0; i < 4; ++i)
        {
            const char ch = m_src[m_pos++];
            int n = -1;
            if (ch >= '0' && ch <= '9')
                n = ch - '0';
            else if (ch >= 'a' && ch <= 'f')
                n = 10 + (ch - 'a');
            else if (ch >= 'A' && ch <= 'F')
                n = 10 + (ch - 'A');
            if (n < 0)
                return false;
            val = (val << 4) | static_cast<uint32_t>(n);
        }
        out = val;
        return true;
    }

    bool ParseString(std::string& out)
    {
        if (m_pos >= m_src.size() || m_src[m_pos] != '"')
            return Fail("Expected '\"'");
        ++m_pos;
        out.clear();

        while (m_pos < m_src.size())
        {
            const char c = m_src[m_pos++];
            if (c == '"')
                return true;
            if (static_cast<unsigned char>(c) < 0x20)
                return Fail("Unescaped control character in string");
            if (c == '\\')
            {
                if (m_pos >= m_src.size())
                    return Fail("Unterminated escape");
                const char esc = m_src[m_pos++];
                switch (esc)
                {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u':
                    {
                        uint32_t cp = 0;
                        if (!ParseHex4(cp))
                            return Fail("Invalid \\u escape");
                        if (cp >= 0xD800 && cp <= 0xDBFF)
                        {
                            if (m_pos + 2 > m_src.size() || m_src[m_pos] != '\\' || m_src[m_pos + 1] != 'u')
                                return Fail("Unpaired high surrogate escape");
                            m_pos += 2;
                            uint32_t low = 0;
                            if (!ParseHex4(low) || low < 0xDC00 || low > 0xDFFF)
                                return Fail("Invalid low surrogate escape");
                            cp = 0x10000u + (((cp - 0xD800u) << 10u) | (low - 0xDC00u));
                        }
                        else if (cp >= 0xDC00 && cp <= 0xDFFF)
                        {
                            return Fail("Unexpected low surrogate escape");
                        }
                        if (!AppendUtf8(cp, out))
                            return Fail("Invalid Unicode code point");
                        break;
                    }
                    default:
                        return Fail("Unknown escape character");
                }
            }
            else
            {
                out.push_back(c);
            }
        }
        return Fail("Unterminated string");
    }

    bool ParseNumber(JsonValue& out)
    {
        const size_t start = m_pos;
        const bool isNegative = (m_src[m_pos] == '-');
        if (isNegative)
            ++m_pos;

        if (m_pos >= m_src.size() || !std::isdigit(static_cast<unsigned char>(m_src[m_pos])))
            return Fail("Invalid number");

        if (m_src[m_pos] == '0')
        {
            ++m_pos;
            if (m_pos < m_src.size() && std::isdigit(static_cast<unsigned char>(m_src[m_pos])))
                return Fail("Leading zero in number");
        }
        else
        {
            while (m_pos < m_src.size() && std::isdigit(static_cast<unsigned char>(m_src[m_pos])))
                ++m_pos;
        }

        bool isFloat = false;
        if (m_pos < m_src.size() && m_src[m_pos] == '.')
        {
            isFloat = true;
            ++m_pos;
            if (m_pos >= m_src.size() || !std::isdigit(static_cast<unsigned char>(m_src[m_pos])))
                return Fail("Invalid fractional number");
            while (m_pos < m_src.size() && std::isdigit(static_cast<unsigned char>(m_src[m_pos])))
                ++m_pos;
        }
        if (m_pos < m_src.size() && (m_src[m_pos] == 'e' || m_src[m_pos] == 'E'))
        {
            isFloat = true;
            ++m_pos;
            if (m_pos < m_src.size() && (m_src[m_pos] == '+' || m_src[m_pos] == '-'))
                ++m_pos;
            if (m_pos >= m_src.size() || !std::isdigit(static_cast<unsigned char>(m_src[m_pos])))
                return Fail("Invalid exponent");
            while (m_pos < m_src.size() && std::isdigit(static_cast<unsigned char>(m_src[m_pos])))
                ++m_pos;
        }

        const std::string_view token = m_src.substr(start, m_pos - start);
        if (!isFloat)
        {
            int64_t iVal = 0;
            const char* begin = token.data();
            const char* end = begin + token.size();
            auto [ptr, ec] = std::from_chars(begin, end, iVal);
            if (ec == std::errc() && ptr == end)
            {
                out = JsonValue(iVal);
                return true;
            }
            if (!isNegative)
            {
                uint64_t uVal = 0;
                auto [uPtr, uEc] = std::from_chars(begin, end, uVal);
                if (uEc == std::errc() && uPtr == end)
                {
                    out = JsonValue(uVal);
                    return true;
                }
            }
        }

        const std::string numStr(token);
        char* endPtr = nullptr;
        const double d = std::strtod(numStr.c_str(), &endPtr);
        if (endPtr != numStr.c_str() + numStr.size() || !std::isfinite(d))
            return Fail("Failed to parse number");
        out = JsonValue(d);
        return true;
    }

    bool ParseArray(JsonValue& out, int depth)
    {
        ++m_pos; // '['
        JsonValue::Array arr;
        SkipWs();
        if (m_pos < m_src.size() && m_src[m_pos] == ']')
        {
            ++m_pos;
            out = JsonValue(std::move(arr));
            return true;
        }

        while (true)
        {
            JsonValue elem;
            if (!ParseValue(elem, depth + 1))
                return false;
            arr.push_back(std::move(elem));
            SkipWs();
            if (m_pos >= m_src.size())
                return Fail("Unterminated array");
            if (m_src[m_pos] == ']')
            {
                ++m_pos;
                break;
            }
            if (m_src[m_pos] != ',')
                return Fail("Expected ',' or ']'");
            ++m_pos;
        }
        out = JsonValue(std::move(arr));
        return true;
    }

    bool ParseObject(JsonValue& out, int depth)
    {
        ++m_pos; // '{'
        JsonValue::Object obj;
        SkipWs();
        if (m_pos < m_src.size() && m_src[m_pos] == '}')
        {
            ++m_pos;
            out = JsonValue(std::move(obj));
            return true;
        }

        while (true)
        {
            SkipWs();
            std::string key;
            if (!ParseString(key))
                return false;
            SkipWs();
            if (m_pos >= m_src.size() || m_src[m_pos] != ':')
                return Fail("Expected ':'");
            ++m_pos;
            JsonValue val;
            if (!ParseValue(val, depth + 1))
                return false;
            obj.insert_or_assign(std::move(key), std::move(val));
            SkipWs();
            if (m_pos >= m_src.size())
                return Fail("Unterminated object");
            if (m_src[m_pos] == '}')
            {
                ++m_pos;
                break;
            }
            if (m_src[m_pos] != ',')
                return Fail("Expected ',' or '}'");
            ++m_pos;
        }
        out = JsonValue(std::move(obj));
        return true;
    }

    std::string_view m_src;
    size_t m_pos = 0;
    std::string m_error;
};

void WriteEscapedString(const std::string& s, std::string& out)
{
    out.push_back('"');
    for (unsigned char c : s)
    {
        switch (c)
        {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20)
                {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                }
                else
                {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

void WriteIndent(std::string& out, int depth)
{
    for (int i = 0; i < depth; ++i)
        out += "  ";
}

void SerializeImpl(const JsonValue& v, std::string& out, bool pretty, int depth)
{
    switch (v.GetType())
    {
        case JsonValue::Type::Null:
            out += "null";
            break;
        case JsonValue::Type::Bool:
            out += (v.AsBool() ? "true" : "false");
            break;
        case JsonValue::Type::Number:
        {
            if (v.GetNumberKind() == JsonValue::NumberKind::Int64)
            {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(v.AsInt64()));
                out += buf;
                break;
            }
            if (v.GetNumberKind() == JsonValue::NumberKind::UInt64)
            {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%llu", static_cast<unsigned long long>(v.AsUInt64()));
                out += buf;
                break;
            }
            const double d = v.AsDouble();
            if (!std::isfinite(d))
            {
                out += "0";
                break;
            }
            double intPart = 0.0;
            if (std::modf(d, &intPart) == 0.0 && d >= -9007199254740991.0 && d <= 9007199254740991.0)
            {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.0f", d);
                out += buf;
            }
            else
            {
                char buf[64];
                std::snprintf(buf, sizeof(buf), "%.6g", d);
                out += buf;
            }
            break;
        }
        case JsonValue::Type::String:
            WriteEscapedString(v.AsString(), out);
            break;
        case JsonValue::Type::Array:
        {
            const auto& arr = v.AsArray();
            if (arr.empty())
            {
                out += "[]";
                break;
            }
            out.push_back('[');
            for (size_t i = 0; i < arr.size(); ++i)
            {
                if (i > 0)
                    out.push_back(',');
                if (pretty)
                {
                    out.push_back('\n');
                    WriteIndent(out, depth + 1);
                }
                SerializeImpl(arr[i], out, pretty, depth + 1);
            }
            if (pretty)
            {
                out.push_back('\n');
                WriteIndent(out, depth);
            }
            out.push_back(']');
            break;
        }
        case JsonValue::Type::Object:
        {
            const auto& obj = v.AsObject();
            if (obj.empty())
            {
                out += "{}";
                break;
            }
            out.push_back('{');
            bool first = true;
            for (const auto& [k, val] : obj)
            {
                if (!first)
                    out.push_back(',');
                first = false;
                if (pretty)
                {
                    out.push_back('\n');
                    WriteIndent(out, depth + 1);
                }
                WriteEscapedString(k, out);
                out += (pretty ? ": " : ":");
                SerializeImpl(val, out, pretty, depth + 1);
            }
            if (pretty)
            {
                out.push_back('\n');
                WriteIndent(out, depth);
            }
            out.push_back('}');
            break;
        }
    }
}

} // namespace

JsonValue MiniJson::Parse(std::string_view input, std::string* outError)
{
    JsonValue out;
    Parse(input, out, outError);
    return out;
}

bool MiniJson::Parse(std::string_view input, JsonValue& outValue, std::string* outError)
{
    Parser p(input);
    return p.ParseRoot(outValue, outError);
}

std::string MiniJson::Stringify(const JsonValue& value, bool pretty)
{
    std::string out;
    out.reserve(512);
    SerializeImpl(value, out, pretty, 0);
    if (pretty)
        out.push_back('\n');
    return out;
}

} // namespace s2m_advertsystem
