#pragma once

#include "core/config_models.h"
#include "core/player_state.h"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace s2m_advertsystem
{

/// Live server snapshot passed into TextFormatter::Expand for placeholder substitution.
struct ServerTextContext
{
    std::string map_name;
    std::string server_name;
    std::string server_ip;
    std::string domain;
    std::string discord;
    std::string website;
    std::string prefix;
    int players = 0;
    int bots = 0;
    int max_players = 0;
    int t_count = 0;
    int ct_count = 0;
    int spec_count = 0;
    int round = 0;
    int score_t = 0;
    int score_ct = 0;
    std::string timeleft;
    std::string nextmap;
    std::string top_player;
    std::string changelog_version;
    std::string time_str;
    std::string short_time_str;
    std::string date_str;
    std::string datetime_str;
    std::unordered_map<std::string, std::string> countdowns;
};

/// Single-pass placeholder expander, chat color normalizer, and Panorama text sanitizer.
class TextFormatter
{
public:
    using PlaceholderResolver = std::function<std::string(
        const ServerTextContext& srv,
        const PlayerSlotState* slot,
        const PlayerPersistentProfile* persistent,
        bool isVip)>;

    using SimplePlaceholderResolver = std::function<std::string()>;

    void RegisterPlaceholder(std::string_view token, PlaceholderResolver resolver);
    void RegisterPlaceholder(std::string_view token, SimplePlaceholderResolver resolver);
    void UnregisterPlaceholder(std::string_view token);
    bool HasPlaceholder(std::string_view token) const;

    /// Single-pass {TOKEN} expansion; replacement text is never re-scanned for tokens.
    std::string Expand(
        std::string_view tpl,
        const ServerTextContext& srvCtx,
        const PlayerSlotState* slotState = nullptr,
        const PlayerPersistentProfile* persistent = nullptr,
        bool isVip = false) const;

    /// Converts legacy {COLOR} tokens to Source2Mod [color] tags and optionally prepends prefix.
    static std::string FormatChat(std::string_view raw, bool usePrefix, std::string_view prefix);

    /// Replaces newlines with " · ", strips [color] and <xml> tags, collapses spaces, and truncates safely.
    static std::string FormatPanorama(std::string_view raw, size_t maxLen = 0);

    /// Strips control chars, newlines, and unsafe bracket/brace/angle-bracket delimiters from player text.
    static std::string SanitizePlayerText(std::string_view raw);

private:
    bool TryResolveToken(
        std::string_view token,
        const ServerTextContext& srvCtx,
        const PlayerSlotState* slotState,
        const PlayerPersistentProfile* persistent,
        bool isVip,
        std::string& outValue) const;

    static std::string NormalizeTokenName(std::string_view token);

    std::unordered_map<std::string, PlaceholderResolver> custom_placeholders_;
};

} // namespace s2m_advertsystem
