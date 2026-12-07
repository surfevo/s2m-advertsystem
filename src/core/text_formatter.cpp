#include "core/text_formatter.h"

#include <array>
#include <cstdint>
#include <utility>

namespace s2m_advertsystem
{
namespace
{

struct ColorTokenMapping
{
    std::string_view upper_name;
    std::string_view chat_tag;
};

inline constexpr std::array<ColorTokenMapping, 25> kColorMappings = {{
    {"DEFAULT", "[default]"},
    {"NORMAL", "[default]"},
    {"WHITE", "[white]"},
    {"DARKRED", "[darkred]"},
    {"GREEN", "[green]"},
    {"LIGHTGREEN", "[lightgreen]"},
    {"LIME", "[lime]"},
    {"RED", "[red]"},
    {"GREY", "[grey]"},
    {"GRAY", "[grey]"},
    {"YELLOW", "[yellow]"},
    {"GOLD", "[gold]"},
    {"ORANGE", "[orange]"},
    {"BLUE", "[blue]"},
    {"LIGHTBLUE", "[lightblue]"},
    {"BLUEGREY", "[lightblue]"},
    {"DARKBLUE", "[darkblue]"},
    {"PURPLE", "[purple]"},
    {"ORCHID", "[orchid]"},
    {"PINK", "[orchid]"},
    {"MAGENTA", "[magenta]"},
    {"OLIVE", "[olive]"},
    {"LIGHTRED", "[lightred]"},
    {"SILVER", "[silver]"},
    {"TEAM", "[team]"},
}};

struct ServerStringField
{
    std::string_view key;
    std::string ServerTextContext::* member;
};

inline constexpr std::array<ServerStringField, 23> kServerStringFields = {{
    {"MAP", &ServerTextContext::map_name},
    {"SERVERNAME", &ServerTextContext::server_name},
    {"SERVER_NAME", &ServerTextContext::server_name},
    {"SERVERIP", &ServerTextContext::server_ip},
    {"SERVER_IP", &ServerTextContext::server_ip},
    {"IP", &ServerTextContext::server_ip},
    {"DOMAIN", &ServerTextContext::domain},
    {"DISCORD", &ServerTextContext::discord},
    {"WEBSITE", &ServerTextContext::website},
    {"PREFIX", &ServerTextContext::prefix},
    {"TIMELEFT", &ServerTextContext::timeleft},
    {"TIME_LEFT", &ServerTextContext::timeleft},
    {"NEXTMAP", &ServerTextContext::nextmap},
    {"NEXT_MAP", &ServerTextContext::nextmap},
    {"TOP_PLAYER", &ServerTextContext::top_player},
    {"TOPPLAYER", &ServerTextContext::top_player},
    {"CHANGELOG_VERSION", &ServerTextContext::changelog_version},
    {"VERSION", &ServerTextContext::changelog_version},
    {"TIME", &ServerTextContext::time_str},
    {"SHORTTIME", &ServerTextContext::short_time_str},
    {"SHORT_TIME", &ServerTextContext::short_time_str},
    {"DATE", &ServerTextContext::date_str},
    {"DATETIME", &ServerTextContext::datetime_str},
}};

struct ServerIntField
{
    std::string_view key;
    int ServerTextContext::* member;
};

inline constexpr std::array<ServerIntField, 15> kServerIntFields = {{
    {"PLAYERS", &ServerTextContext::players},
    {"BOTS", &ServerTextContext::bots},
    {"MAXPLAYERS", &ServerTextContext::max_players},
    {"MAX_PLAYERS", &ServerTextContext::max_players},
    {"T_COUNT", &ServerTextContext::t_count},
    {"TCOUNT", &ServerTextContext::t_count},
    {"CT_COUNT", &ServerTextContext::ct_count},
    {"CTCOUNT", &ServerTextContext::ct_count},
    {"SPEC_COUNT", &ServerTextContext::spec_count},
    {"SPECCOUNT", &ServerTextContext::spec_count},
    {"ROUND", &ServerTextContext::round},
    {"SCORE_T", &ServerTextContext::score_t},
    {"SCORET", &ServerTextContext::score_t},
    {"SCORE_CT", &ServerTextContext::score_ct},
    {"SCORECT", &ServerTextContext::score_ct},
}};

std::string ToUpperAscii(std::string_view input)
{
    std::string out;
    out.reserve(input.size());
    for (unsigned char ch : input)
    {
        if (ch >= 'a' && ch <= 'z')
            out.push_back(static_cast<char>(ch - 'a' + 'A'));
        else
            out.push_back(static_cast<char>(ch));
    }
    return out;
}

std::string_view TrimAscii(std::string_view input)
{
    size_t start = 0;
    while (start < input.size() &&
           (input[start] == ' ' || input[start] == '\t' || input[start] == '\r' || input[start] == '\n'))
    {
        ++start;
    }

    size_t end = input.size();
    while (end > start &&
           (input[end - 1] == ' ' || input[end - 1] == '\t' || input[end - 1] == '\r' || input[end - 1] == '\n'))
    {
        --end;
    }

    return input.substr(start, end - start);
}

std::string CollapseAndTrimSpaces(std::string_view input)
{
    std::string out;
    out.reserve(input.size());
    bool prevSpace = true;
    for (unsigned char ch : input)
    {
        if (ch == ' ' || ch == '\t')
        {
            if (!prevSpace)
            {
                out.push_back(' ');
                prevSpace = true;
            }
        }
        else
        {
            out.push_back(static_cast<char>(ch));
            prevSpace = false;
        }
    }
    if (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out;
}

std::string_view LookupChatColorTag(std::string_view token)
{
    const std::string upper = ToUpperAscii(token);
    for (const auto& entry : kColorMappings)
    {
        if (upper == entry.upper_name)
            return entry.chat_tag;
    }
    return {};
}

bool IsStripablePanoramaBracketTag(std::string_view inner)
{
    if (inner.empty())
        return false;
    if (inner.front() == '/' || inner.front() == '#')
        return true;
    return !LookupChatColorTag(inner).empty();
}

bool IsXmlLikeTagStart(char ch)
{
    const unsigned char u = static_cast<unsigned char>(ch);
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || u == '/' || u == '!' || u == '?';
}

size_t FindUtf8SafePrefixLength(std::string_view text, size_t maxBytes)
{
    if (text.size() <= maxBytes)
        return text.size();

    size_t pos = maxBytes;
    while (pos > 0 && (static_cast<unsigned char>(text[pos]) & 0xC0u) == 0x80u)
        --pos;
    return pos;
}

std::string TeamDisplayLabel(int team)
{
    switch (team)
    {
    case 1:
        return "SPEC";
    case 2:
        return "T";
    case 3:
        return "CT";
    default:
        return "UNASSIGNED";
    }
}

/// Single-pass scanner over {TOKEN} segments; never re-scans substituted output.
template <typename ResolverFn>
std::string ScanAndReplaceBracedTokens(std::string_view input, ResolverFn&& resolveToken)
{
    std::string out;
    out.reserve(input.size());

    size_t i = 0;
    while (i < input.size())
    {
        const size_t openPos = input.find('{', i);
        if (openPos == std::string_view::npos)
        {
            out.append(input.substr(i));
            break;
        }

        if (openPos > i)
            out.append(input.substr(i, openPos - i));

        size_t scan = openPos + 1;
        size_t closePos = std::string_view::npos;
        bool nestedOpen = false;
        while (scan < input.size())
        {
            if (input[scan] == '{')
            {
                nestedOpen = true;
                break;
            }
            if (input[scan] == '}')
            {
                closePos = scan;
                break;
            }
            ++scan;
        }

        if (nestedOpen)
        {
            out.append(input.substr(openPos, scan - openPos));
            i = scan;
            continue;
        }

        if (closePos == std::string_view::npos)
        {
            out.append(input.substr(openPos));
            break;
        }

        const std::string_view token = input.substr(openPos + 1, closePos - openPos - 1);
        std::string replacement;
        if (resolveToken(token, replacement))
            out.append(replacement);
        else
            out.append(input.substr(openPos, closePos - openPos + 1));

        i = closePos + 1;
    }

    return out;
}

} // namespace

std::string TextFormatter::NormalizeTokenName(std::string_view token)
{
    std::string_view trimmed = TrimAscii(token);
    if (trimmed.size() >= 2 && trimmed.front() == '{' && trimmed.back() == '}')
        trimmed = TrimAscii(trimmed.substr(1, trimmed.size() - 2));
    return ToUpperAscii(trimmed);
}

void TextFormatter::RegisterPlaceholder(std::string_view token, PlaceholderResolver resolver)
{
    const std::string key = NormalizeTokenName(token);
    if (key.empty())
        return;

    if (!resolver)
    {
        custom_placeholders_.erase(key);
        return;
    }
    custom_placeholders_[key] = std::move(resolver);
}

void TextFormatter::RegisterPlaceholder(std::string_view token, SimplePlaceholderResolver resolver)
{
    if (!resolver)
    {
        UnregisterPlaceholder(token);
        return;
    }

    RegisterPlaceholder(
        token,
        [fn = std::move(resolver)](
            const ServerTextContext&,
            const PlayerSlotState*,
            const PlayerPersistentProfile*,
            bool) {
            return fn();
        });
}

void TextFormatter::UnregisterPlaceholder(std::string_view token)
{
    const std::string key = NormalizeTokenName(token);
    if (!key.empty())
        custom_placeholders_.erase(key);
}

bool TextFormatter::HasPlaceholder(std::string_view token) const
{
    const std::string key = NormalizeTokenName(token);
    return !key.empty() && custom_placeholders_.find(key) != custom_placeholders_.end();
}

bool TextFormatter::TryResolveToken(
    std::string_view token,
    const ServerTextContext& srvCtx,
    const PlayerSlotState* slotState,
    const PlayerPersistentProfile* persistent,
    bool isVip,
    std::string& outValue) const
{
    if (token.empty())
        return false;

    const std::string upper = ToUpperAscii(token);

    if (const auto customIt = custom_placeholders_.find(upper); customIt != custom_placeholders_.end())
    {
        outValue = customIt->second(srvCtx, slotState, persistent, isVip);
        return true;
    }

    constexpr std::string_view kCountdownPrefix = "COUNTDOWN:";
    if (upper.size() > kCountdownPrefix.size() &&
        upper.compare(0, kCountdownPrefix.size(), kCountdownPrefix) == 0)
    {
        const std::string idUpper = std::string(TrimAscii(std::string_view(upper).substr(kCountdownPrefix.size())));
        if (const auto it = srvCtx.countdowns.find(idUpper); it != srvCtx.countdowns.end())
        {
            outValue = it->second;
            return true;
        }
        for (const auto& kv : srvCtx.countdowns)
        {
            if (ToUpperAscii(kv.first) == idUpper)
            {
                outValue = kv.second;
                return true;
            }
        }
        return false;
    }

    for (const auto& field : kServerStringFields)
    {
        if (upper == field.key)
        {
            outValue = srvCtx.*(field.member);
            return true;
        }
    }

    for (const auto& field : kServerIntFields)
    {
        if (upper == field.key)
        {
            outValue = std::to_string(srvCtx.*(field.member));
            return true;
        }
    }

    if (upper == "NAME")
    {
        outValue = slotState ? SanitizePlayerText(slotState->name) : std::string();
        return true;
    }
    if (upper == "STEAMID" || upper == "STEAMID64")
    {
        outValue = slotState ? std::to_string(slotState->steam_id64) : std::string();
        return true;
    }
    if (upper == "USERID")
    {
        outValue = slotState ? std::to_string(slotState->user_id) : std::string();
        return true;
    }
    if (upper == "SLOT")
    {
        outValue = slotState ? std::to_string(slotState->slot) : std::string();
        return true;
    }
    if (upper == "PING")
    {
        outValue = slotState ? std::to_string(slotState->ping) : std::string("0");
        return true;
    }
    if (upper == "TEAM")
    {
        outValue = slotState ? TeamDisplayLabel(slotState->team) : std::string();
        return true;
    }
    if (upper == "LANG" || upper == "LANGUAGE")
    {
        if (persistent && !persistent->language_override.empty())
            outValue = SanitizePlayerText(persistent->language_override);
        else if (slotState)
            outValue = SanitizePlayerText(slotState->language);
        else
            outValue.clear();
        return true;
    }
    if (upper == "PLAYTIME")
    {
        outValue = persistent ? std::to_string(persistent->total_playtime_minutes) : std::string("0");
        return true;
    }
    if (upper == "SESSIONS")
    {
        outValue = persistent ? std::to_string(persistent->session_count) : std::string("0");
        return true;
    }
    if (upper == "VIP")
    {
        outValue = isVip ? "VIP" : "";
        return true;
    }

    return false;
}

std::string TextFormatter::Expand(
    std::string_view tpl,
    const ServerTextContext& srvCtx,
    const PlayerSlotState* slotState,
    const PlayerPersistentProfile* persistent,
    bool isVip) const
{
    return ScanAndReplaceBracedTokens(
        tpl,
        [&](std::string_view token, std::string& outReplacement) {
            return TryResolveToken(token, srvCtx, slotState, persistent, isVip, outReplacement);
        });
}

std::string TextFormatter::FormatChat(std::string_view raw, bool usePrefix, std::string_view prefix)
{
    std::string converted = ScanAndReplaceBracedTokens(
        raw,
        [](std::string_view token, std::string& outReplacement) {
            const std::string_view tag = LookupChatColorTag(token);
            if (tag.empty())
                return false;
            outReplacement.assign(tag);
            return true;
        });

    if (usePrefix && !prefix.empty() && !converted.empty())
    {
        std::string out;
        out.reserve(prefix.size() + 1 + converted.size());
        out.append(prefix);
        out.push_back(' ');
        out.append(converted);
        return out;
    }

    return converted;
}

std::string TextFormatter::FormatPanorama(std::string_view raw, size_t maxLen)
{
    std::string cleaned;
    cleaned.reserve(raw.size());

    for (size_t i = 0; i < raw.size();)
    {
        const unsigned char ch = static_cast<unsigned char>(raw[i]);

        if (ch == '\r')
        {
            if (i + 1 < raw.size() && raw[i + 1] == '\n')
                ++i;
            cleaned.append(" \xC2\xB7 ");
            ++i;
            continue;
        }
        if (ch == '\n')
        {
            cleaned.append(" \xC2\xB7 ");
            ++i;
            continue;
        }
        if (ch == '\\' && i + 1 < raw.size() && raw[i + 1] == 'n')
        {
            cleaned.append(" \xC2\xB7 ");
            i += 2;
            continue;
        }

        if (ch == '<' && i + 1 < raw.size() && IsXmlLikeTagStart(raw[i + 1]))
        {
            size_t scan = i + 1;
            bool closed = false;
            while (scan < raw.size())
            {
                if (raw[scan] == '<')
                    break;
                if (raw[scan] == '>')
                {
                    closed = true;
                    break;
                }
                ++scan;
            }
            if (closed)
            {
                i = scan + 1;
                continue;
            }
        }

        if (ch == '[')
        {
            size_t scan = i + 1;
            bool closed = false;
            while (scan < raw.size())
            {
                if (raw[scan] == '[')
                    break;
                if (raw[scan] == ']')
                {
                    closed = true;
                    break;
                }
                ++scan;
            }
            if (closed && IsStripablePanoramaBracketTag(raw.substr(i + 1, scan - i - 1)))
            {
                i = scan + 1;
                continue;
            }
        }

        if (ch < 0x20 || ch == 0x7F)
        {
            if (ch == '\t')
                cleaned.push_back(' ');
            ++i;
            continue;
        }

        cleaned.push_back(static_cast<char>(ch));
        ++i;
    }

    std::string out = CollapseAndTrimSpaces(cleaned);

    if (maxLen > 0 && out.size() > maxLen)
    {
        if (maxLen <= 3)
        {
            out.resize(FindUtf8SafePrefixLength(out, maxLen));
        }
        else
        {
            size_t cut = FindUtf8SafePrefixLength(out, maxLen - 3);
            while (cut > 0 && out[cut - 1] == ' ')
                --cut;
            out.resize(cut);
            out.append("...");
        }
    }

    return out;
}

std::string TextFormatter::SanitizePlayerText(std::string_view raw)
{
    std::string cleaned;
    cleaned.reserve(raw.size());

    for (unsigned char ch : raw)
    {
        if (ch == '\r' || ch == '\n' || ch == '\t')
        {
            cleaned.push_back(' ');
            continue;
        }
        if (ch < 0x20 || ch == 0x7F)
            continue;
        if (ch == '[' || ch == ']' || ch == '{' || ch == '}' || ch == '<' || ch == '>')
            continue;
        cleaned.push_back(static_cast<char>(ch));
    }

    std::string out = CollapseAndTrimSpaces(cleaned);
    constexpr size_t kMaxPlayerTextBytes = 128;
    if (out.size() > kMaxPlayerTextBytes)
    {
        size_t cut = FindUtf8SafePrefixLength(out, kMaxPlayerTextBytes);
        while (cut > 0 && out[cut - 1] == ' ')
            --cut;
        out.resize(cut);
    }
    return out;
}

} // namespace s2m_advertsystem
