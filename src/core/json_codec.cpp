#include "core/json_codec.h"

#include "core/mini_json.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace s2m_advertsystem
{

namespace
{

std::string_view TrimAscii(std::string_view sv)
{
    while (!sv.empty())
    {
        const char c = sv.front();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            sv.remove_prefix(1);
        else
            break;
    }
    while (!sv.empty())
    {
        const char c = sv.back();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            sv.remove_suffix(1);
        else
            break;
    }
    return sv;
}

bool StartsWithIgnoreCase(std::string_view sv, std::string_view prefix)
{
    if (sv.size() < prefix.size())
        return false;
    for (size_t i = 0; i < prefix.size(); ++i)
    {
        char a = sv[i];
        char b = prefix[i];
        if (a >= 'A' && a <= 'Z')
            a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z')
            b = static_cast<char>(b - 'A' + 'a');
        if (a != b)
            return false;
    }
    return true;
}

int Base64CharValue(char c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return 26 + (c - 'a');
    if (c >= '0' && c <= '9')
        return 52 + (c - '0');
    if (c == '+')
        return 62;
    if (c == '/')
        return 63;
    return -1;
}

bool DecodeBase64(std::string_view input, std::string& outBytes, std::string& outError)
{
    outBytes.clear();
    const std::string_view trimmed = TrimAscii(input);
    if (trimmed.empty())
    {
        outError = "Base64 payload is empty";
        return false;
    }
    if ((trimmed.size() % 4) != 0)
    {
        outError = "Invalid Base64 length";
        return false;
    }

    outBytes.reserve((trimmed.size() / 4) * 3);
    for (size_t i = 0; i < trimmed.size(); i += 4)
    {
        const bool isLastBlock = (i + 4 == trimmed.size());
        const char c0 = trimmed[i];
        const char c1 = trimmed[i + 1];
        const char c2 = trimmed[i + 2];
        const char c3 = trimmed[i + 3];

        const int v0 = Base64CharValue(c0);
        const int v1 = Base64CharValue(c1);
        if (v0 < 0 || v1 < 0)
        {
            outError = "Invalid Base64 character";
            return false;
        }

        int v2 = 0;
        int v3 = 0;
        bool pad2 = false;
        bool pad3 = false;

        if (c2 == '=')
        {
            if (!isLastBlock || c3 != '=')
            {
                outError = "Invalid Base64 padding";
                return false;
            }
            pad2 = true;
            pad3 = true;
        }
        else
        {
            v2 = Base64CharValue(c2);
            if (v2 < 0)
            {
                outError = "Invalid Base64 character";
                return false;
            }
            if (c3 == '=')
            {
                if (!isLastBlock)
                {
                    outError = "Invalid Base64 padding";
                    return false;
                }
                pad3 = true;
            }
            else
            {
                v3 = Base64CharValue(c3);
                if (v3 < 0)
                {
                    outError = "Invalid Base64 character";
                    return false;
                }
            }
        }

        const uint32_t triple = (static_cast<uint32_t>(v0) << 18) |
                                (static_cast<uint32_t>(v1) << 12) |
                                (static_cast<uint32_t>(v2) << 6) |
                                static_cast<uint32_t>(v3);

        outBytes.push_back(static_cast<char>((triple >> 16) & 0xFF));
        if (!pad2)
            outBytes.push_back(static_cast<char>((triple >> 8) & 0xFF));
        if (!pad3)
            outBytes.push_back(static_cast<char>(triple & 0xFF));
    }

    return true;
}

bool IsAllowedPushAction(std::string_view action)
{
    static constexpr std::array<std::string_view, 14> kAllowed = {{
        "toast",
        "pill",
        "announce",
        "countdown",
        "stop_countdown",
        "poll",
        "stop_poll",
        "audio",
        "quiet_mode",
        "metric",
        "keyhints",
        "summary",
        "quickgrid",
        "nextad",
    }};
    for (const auto allowed : kAllowed)
    {
        if (action == allowed)
            return true;
    }
    return false;
}

template <typename EnumT, typename TryParseFn>
void ReadEnumField(const JsonValue& obj,
                   std::string_view key,
                   EnumT& target,
                   TryParseFn tryParse,
                   std::string_view context,
                   std::vector<std::string>& warnings)
{
    const JsonValue* val = obj.Find(key);
    if (!val)
        return;
    if (!val->IsString())
    {
        warnings.push_back(std::string(context) + ": field '" + std::string(key) + "' must be a string");
        return;
    }
    EnumT parsed{};
    if (tryParse(val->AsString(), parsed))
        target = parsed;
    else
        warnings.push_back(std::string(context) + ": unknown value '" + val->AsString() + "' for '" + std::string(key) + "'");
}

JsonValue EncodeStringArray(const std::vector<std::string>& vec)
{
    JsonValue::Array arr;
    arr.reserve(vec.size());
    for (const auto& s : vec)
        arr.emplace_back(s);
    return JsonValue(std::move(arr));
}

void DecodeStringArrayField(const JsonValue& obj,
                            std::string_view key,
                            std::vector<std::string>& out,
                            std::string_view context,
                            std::vector<std::string>& warnings)
{
    const JsonValue* val = obj.Find(key);
    if (!val)
        return;
    if (!val->IsArray())
    {
        warnings.push_back(std::string(context) + ": field '" + std::string(key) + "' must be an array");
        return;
    }
    out.clear();
    for (const auto& elem : val->AsArray())
    {
        if (elem.IsString())
            out.push_back(elem.AsString());
        else
            warnings.push_back(std::string(context) + ": non-string element in '" + std::string(key) + "'");
    }
}

JsonValue EncodeIntArray(const std::vector<int>& vec)
{
    JsonValue::Array arr;
    arr.reserve(vec.size());
    for (int v : vec)
        arr.emplace_back(v);
    return JsonValue(std::move(arr));
}

void DecodeIntArrayField(const JsonValue& obj,
                         std::string_view key,
                         std::vector<int>& out,
                         std::string_view context,
                         std::vector<std::string>& warnings)
{
    const JsonValue* val = obj.Find(key);
    if (!val)
        return;
    if (!val->IsArray())
    {
        warnings.push_back(std::string(context) + ": field '" + std::string(key) + "' must be an array");
        return;
    }
    out.clear();
    for (const auto& elem : val->AsArray())
    {
        if (elem.IsNumber())
            out.push_back(elem.AsInt());
        else
            warnings.push_back(std::string(context) + ": non-number element in '" + std::string(key) + "'");
    }
}

JsonValue EncodeStringMap(const std::map<std::string, std::string>& m)
{
    JsonValue obj = JsonValue::MakeObject();
    for (const auto& [k, v] : m)
        obj.Set(k, v);
    return obj;
}

void DecodeStringMapField(const JsonValue& obj,
                          std::string_view key,
                          std::map<std::string, std::string>& out,
                          std::string_view context,
                          std::vector<std::string>& warnings)
{
    const JsonValue* val = obj.Find(key);
    if (!val)
        return;
    if (!val->IsObject())
    {
        warnings.push_back(std::string(context) + ": field '" + std::string(key) + "' must be an object");
        return;
    }
    out.clear();
    for (const auto& [k, v] : val->AsObject())
    {
        if (v.IsString())
            out[k] = v.AsString();
        else
            warnings.push_back(std::string(context) + ": non-string value in map '" + std::string(key) + "' for key '" + k + "'");
    }
}

JsonValue EncodeKeyHintItems(const std::vector<KeyHintItem>& items)
{
    JsonValue::Array arr;
    arr.reserve(items.size());
    for (const auto& item : items)
    {
        JsonValue o = JsonValue::MakeObject();
        o.Set("key", item.key);
        o.Set("label", item.label);
        arr.push_back(std::move(o));
    }
    return JsonValue(std::move(arr));
}

void DecodeKeyHintItems(const JsonValue& arrVal, std::vector<KeyHintItem>& out, std::string_view context, std::vector<std::string>* warnings)
{
    out.clear();
    for (const auto& elem : arrVal.AsArray())
    {
        if (elem.IsObject())
        {
            KeyHintItem item;
            item.key = elem.GetString("key");
            item.label = elem.GetString("label");
            out.push_back(std::move(item));
        }
        else if (elem.IsString())
        {
            KeyHintItem item;
            item.label = elem.AsString();
            out.push_back(std::move(item));
        }
        else if (warnings)
        {
            warnings->push_back(std::string(context) + ": invalid keyhint item element");
        }
    }
}

JsonValue EncodeQuickGridTiles(const std::vector<QuickGridTile>& tiles)
{
    JsonValue::Array arr;
    arr.reserve(tiles.size());
    for (const auto& tile : tiles)
    {
        JsonValue o = JsonValue::MakeObject();
        o.Set("id", tile.id);
        o.Set("icon", tile.icon);
        o.Set("title", tile.title);
        o.Set("subtitle", tile.subtitle);
        o.Set("command", tile.command);
        o.Set("tone", ToString(tile.tone));
        arr.push_back(std::move(o));
    }
    return JsonValue(std::move(arr));
}

void DecodeQuickGridTiles(const JsonValue& arrVal, std::vector<QuickGridTile>& out, std::string_view context, std::vector<std::string>* warnings)
{
    out.clear();
    for (const auto& elem : arrVal.AsArray())
    {
        if (!elem.IsObject())
        {
            if (warnings)
                warnings->push_back(std::string(context) + ": quick_grid tile must be an object");
            continue;
        }
        QuickGridTile tile;
        tile.id = elem.GetString("id");
        tile.icon = elem.GetString("icon");
        tile.title = elem.GetString("title");
        tile.subtitle = elem.GetString("subtitle");
        tile.command = elem.GetString("command");
        if (warnings)
            ReadEnumField(elem, "tone", tile.tone, TryParseTone, context, *warnings);
        else
            tile.tone = ParseTone(elem.GetString("tone", "Info"), Tone::Info);
        out.push_back(std::move(tile));
    }
}

JsonValue EncodeDeliveryRule(const DeliveryRule& r)
{
    JsonValue o = JsonValue::MakeObject();
    o.Set("enabled", r.enabled);
    o.Set("visibility", ToString(r.visibility));
    o.Set("defer_if_blocked", r.defer_if_blocked);
    o.Set("defer_ttl_seconds", r.defer_ttl_seconds);
    o.Set("min_players", r.min_players);
    o.Set("max_players", r.max_players);
    o.Set("min_round", r.min_round);
    o.Set("max_round", r.max_round);
    o.Set("maps", EncodeStringArray(r.maps));
    o.Set("days_of_week", EncodeIntArray(r.days_of_week));
    o.Set("time_window_start", r.time_window_start);
    o.Set("time_window_end", r.time_window_end);
    o.Set("start_date_utc", r.start_date_utc);
    o.Set("end_date_utc", r.end_date_utc);

    JsonValue::Array teamArr;
    teamArr.reserve(r.teams.size());
    for (const auto t : r.teams)
        teamArr.emplace_back(ToString(t));
    o.Set("teams", JsonValue(std::move(teamArr)));

    o.Set("require_permission", r.require_permission);
    o.Set("exclude_permission", r.exclude_permission);
    o.Set("min_playtime_minutes", r.min_playtime_minutes);
    o.Set("max_playtime_minutes", r.max_playtime_minutes);
    o.Set("cooldown_per_player_seconds", r.cooldown_per_player_seconds);
    o.Set("max_shows_per_session", r.max_shows_per_session);
    o.Set("max_shows_lifetime", r.max_shows_lifetime);
    o.Set("coalesce_key", r.coalesce_key);
    return o;
}

void DecodeDeliveryRule(const JsonValue& o, DeliveryRule& r, std::string_view context, std::vector<std::string>& warnings)
{
    r.enabled = o.GetBool("enabled", r.enabled);
    ReadEnumField(o, "visibility", r.visibility, TryParseVisibility, context, warnings);
    r.defer_if_blocked = o.GetBool("defer_if_blocked", r.defer_if_blocked);
    r.defer_ttl_seconds = o.GetInt("defer_ttl_seconds", r.defer_ttl_seconds);
    r.min_players = o.GetInt("min_players", r.min_players);
    r.max_players = o.GetInt("max_players", r.max_players);
    r.min_round = o.GetInt("min_round", r.min_round);
    r.max_round = o.GetInt("max_round", r.max_round);
    DecodeStringArrayField(o, "maps", r.maps, context, warnings);
    DecodeIntArrayField(o, "days_of_week", r.days_of_week, context, warnings);
    r.time_window_start = o.GetString("time_window_start", r.time_window_start);
    r.time_window_end = o.GetString("time_window_end", r.time_window_end);
    r.start_date_utc = o.GetString("start_date_utc", r.start_date_utc);
    r.end_date_utc = o.GetString("end_date_utc", r.end_date_utc);

    if (const JsonValue* teamsVal = o.Find("teams"))
    {
        if (!teamsVal->IsArray())
        {
            warnings.push_back(std::string(context) + ": field 'teams' must be an array");
        }
        else
        {
            r.teams.clear();
            for (const auto& elem : teamsVal->AsArray())
            {
                TargetTeam team = TargetTeam::All;
                if (elem.IsString() && TryParseTargetTeam(elem.AsString(), team))
                    r.teams.push_back(team);
                else
                    warnings.push_back(std::string(context) + ": invalid team value in 'teams'");
            }
        }
    }

    r.require_permission = o.GetString("require_permission", r.require_permission);
    r.exclude_permission = o.GetString("exclude_permission", r.exclude_permission);
    r.min_playtime_minutes = o.GetInt("min_playtime_minutes", r.min_playtime_minutes);
    r.max_playtime_minutes = o.GetInt("max_playtime_minutes", r.max_playtime_minutes);
    r.cooldown_per_player_seconds = o.GetInt("cooldown_per_player_seconds", r.cooldown_per_player_seconds);
    r.max_shows_per_session = o.GetInt("max_shows_per_session", r.max_shows_per_session);
    r.max_shows_lifetime = o.GetInt("max_shows_lifetime", r.max_shows_lifetime);
    r.coalesce_key = o.GetString("coalesce_key", r.coalesce_key);
}

JsonValue EncodeBroadcastEntry(const BroadcastEntry& e)
{
    JsonValue o = JsonValue::MakeObject();
    o.Set("id", e.id);
    o.Set("enabled", e.enabled);
    o.Set("weight", e.weight);
    o.Set("category", ToString(e.category));
    o.Set("priority", ToString(e.priority));
    o.Set("channel", ToString(e.channel));
    o.Set("tone", ToString(e.tone));
    o.Set("title", e.title);
    o.Set("text", e.text);
    o.Set("chat_text", e.chat_text);
    o.Set("badge", e.badge);
    o.Set("localized_title", EncodeStringMap(e.localized_title));
    o.Set("localized_text", EncodeStringMap(e.localized_text));
    o.Set("localized_chat_text", EncodeStringMap(e.localized_chat_text));
    o.Set("duration_seconds", e.duration_seconds);
    o.Set("sound_event", e.sound_event);
    o.Set("record_inbox", e.record_inbox);
    o.Set("action_label", e.action_label);
    o.Set("action_command", e.action_command);
    o.Set("dismiss_behavior", ToString(e.dismiss_behavior));
    o.Set("snooze_hours", e.snooze_hours);
    o.Set("rule", EncodeDeliveryRule(e.rule));
    return o;
}

BroadcastEntry DecodeBroadcastEntry(const JsonValue& o, std::vector<std::string>& warnings)
{
    BroadcastEntry e;
    e.id = o.GetString("id");
    const std::string ctx = e.id.empty() ? "broadcast_entry" : ("broadcast '" + e.id + "'");
    e.enabled = o.GetBool("enabled", e.enabled);
    e.weight = o.GetInt("weight", e.weight);
    ReadEnumField(o, "category", e.category, TryParseCategory, ctx, warnings);
    ReadEnumField(o, "priority", e.priority, TryParsePriority, ctx, warnings);
    ReadEnumField(o, "channel", e.channel, TryParseChannel, ctx, warnings);
    ReadEnumField(o, "tone", e.tone, TryParseTone, ctx, warnings);
    e.title = o.GetString("title");
    e.text = o.GetString("text");
    e.chat_text = o.GetString("chat_text");
    e.badge = o.GetString("badge");
    DecodeStringMapField(o, "localized_title", e.localized_title, ctx, warnings);
    DecodeStringMapField(o, "localized_text", e.localized_text, ctx, warnings);
    DecodeStringMapField(o, "localized_chat_text", e.localized_chat_text, ctx, warnings);
    e.duration_seconds = o.GetFloat("duration_seconds", e.duration_seconds);
    e.sound_event = o.GetString("sound_event");
    e.record_inbox = o.GetBool("record_inbox", e.record_inbox);
    e.action_label = o.GetString("action_label");
    e.action_command = o.GetString("action_command");
    ReadEnumField(o, "dismiss_behavior", e.dismiss_behavior, TryParseDismissBehavior, ctx, warnings);
    e.snooze_hours = o.GetInt("snooze_hours", e.snooze_hours);
    if (const JsonValue* ruleVal = o.Find("rule"))
    {
        if (ruleVal->IsObject())
            DecodeDeliveryRule(*ruleVal, e.rule, ctx + ".rule", warnings);
        else
            warnings.push_back(ctx + ": field 'rule' must be an object");
    }
    return e;
}

const JsonValue* FindObjectSection(const JsonValue& root, std::string_view key, std::vector<std::string>& warnings)
{
    const JsonValue* sec = root.Find(key);
    if (!sec)
        return nullptr;
    if (!sec->IsObject())
    {
        warnings.push_back("Config section '" + std::string(key) + "' must be an object");
        return nullptr;
    }
    return sec;
}

} // namespace

std::string JsonCodec::EncodeConfig(const AdvertConfig& cfg, bool pretty)
{
    JsonValue root = JsonValue::MakeObject();
    root.Set("schema_version", cfg.schema_version);

    {
        JsonValue g = JsonValue::MakeObject();
        g.Set("enabled", cfg.general.enabled);
        g.Set("enable_prefix", cfg.general.enable_prefix);
        g.Set("prefix", cfg.general.prefix);
        g.Set("server_name_override", cfg.general.server_name_override);
        g.Set("server_domain", cfg.general.server_domain);
        g.Set("discord_invite", cfg.general.discord_invite);
        g.Set("website_url", cfg.general.website_url);
        g.Set("default_language", cfg.general.default_language);
        g.Set("skip_bots", cfg.general.skip_bots);
        g.Set("quiet_mode", cfg.general.quiet_mode);
        g.Set("snapshot_interval_seconds", cfg.general.snapshot_interval_seconds);
        g.Set("log_to_console", cfg.general.log_to_console);
        g.Set("debug", cfg.general.debug);
        root.Set("general", std::move(g));
    }

    {
        JsonValue h = JsonValue::MakeObject();
        h.Set("prefer_custom_hud", cfg.hud.prefer_custom_hud);
        h.Set("fallback_to_chat_when_hud_hidden", cfg.hud.fallback_to_chat_when_hud_hidden);
        h.Set("show_brand_corner", cfg.hud.show_brand_corner);
        h.Set("brand_title", cfg.hud.brand_title);
        h.Set("brand_mode", cfg.hud.brand_mode);
        h.Set("brand_meta_template", cfg.hud.brand_meta_template);
        h.Set("enable_live_ticker", cfg.hud.enable_live_ticker);
        h.Set("ticker_visibility", ToString(cfg.hud.ticker_visibility));
        h.Set("ticker_rotate_seconds", cfg.hud.ticker_rotate_seconds);
        h.Set("ticker_badge", cfg.hud.ticker_badge);
        h.Set("ticker_right_template", cfg.hud.ticker_right_template);
        h.Set("ticker_items", EncodeStringArray(cfg.hud.ticker_items));
        h.Set("default_toast_duration_seconds", cfg.hud.default_toast_duration_seconds);
        h.Set("default_pill_duration_seconds", cfg.hud.default_pill_duration_seconds);
        h.Set("default_prompt_duration_seconds", cfg.hud.default_prompt_duration_seconds);
        h.Set("poll_use_mouse", cfg.hud.poll_use_mouse);
        h.Set("enable_metric_widget", cfg.hud.enable_metric_widget);
        h.Set("metric_visibility", ToString(cfg.hud.metric_visibility));
        h.Set("metric_eyebrow", cfg.hud.metric_eyebrow);
        h.Set("metric_value_template", cfg.hud.metric_value_template);
        h.Set("metric_unit", cfg.hud.metric_unit);
        h.Set("metric_label", cfg.hud.metric_label);
        h.Set("metric_sub_template", cfg.hud.metric_sub_template);
        h.Set("metric_refresh_seconds", cfg.hud.metric_refresh_seconds);
        h.Set("enable_keyhints_widget", cfg.hud.enable_keyhints_widget);
        h.Set("keyhints_visibility", ToString(cfg.hud.keyhints_visibility));
        h.Set("keyhints_title", cfg.hud.keyhints_title);
        h.Set("keyhints_items", EncodeKeyHintItems(cfg.hud.keyhints_items));
        h.Set("enable_quick_grid", cfg.hud.enable_quick_grid);
        h.Set("quick_grid_eyebrow", cfg.hud.quick_grid_eyebrow);
        h.Set("quick_grid_title", cfg.hud.quick_grid_title);
        h.Set("quick_grid_hint", cfg.hud.quick_grid_hint);
        h.Set("quick_grid_tiles", EncodeQuickGridTiles(cfg.hud.quick_grid_tiles));
        root.Set("hud", std::move(h));
    }

    {
        JsonValue b = JsonValue::MakeObject();
        b.Set("max_toasts_per_minute", cfg.budget.max_toasts_per_minute);
        b.Set("max_prompts_per_5min", cfg.budget.max_prompts_per_5min);
        b.Set("coalesce_window_seconds", cfg.budget.coalesce_window_seconds);
        b.Set("combat_safe_seconds", cfg.budget.combat_safe_seconds);
        b.Set("deferred_max_queue_per_player", cfg.budget.deferred_max_queue_per_player);
        b.Set("deferred_default_ttl_seconds", cfg.budget.deferred_default_ttl_seconds);
        b.Set("join_flood_guard_seconds", cfg.budget.join_flood_guard_seconds);
        root.Set("budget", std::move(b));
    }

    {
        JsonValue s = JsonValue::MakeObject();
        s.Set("enable_sounds", cfg.sound.enable_sounds);
        s.Set("sound_cooldown_seconds", cfg.sound.sound_cooldown_seconds);
        s.Set("default_toast_sound", cfg.sound.default_toast_sound);
        s.Set("default_pill_sound", cfg.sound.default_pill_sound);
        s.Set("default_announce_sound", cfg.sound.default_announce_sound);
        s.Set("default_prompt_sound", cfg.sound.default_prompt_sound);
        s.Set("default_poll_sound", cfg.sound.default_poll_sound);
        s.Set("default_countdown_tick_sound", cfg.sound.default_countdown_tick_sound);
        s.Set("default_countdown_finish_sound", cfg.sound.default_countdown_finish_sound);
        s.Set("default_volume", cfg.sound.default_volume);
        s.Set("default_pitch", cfg.sound.default_pitch);
        root.Set("sound", std::move(s));
    }

    {
        JsonValue a = JsonValue::MakeObject();
        a.Set("enabled", cfg.audio.enabled);
        a.Set("default_volume", cfg.audio.default_volume);
        a.Set("default_pitch", cfg.audio.default_pitch);
        a.Set("precache_sound_event_files", EncodeStringArray(cfg.audio.precache_sound_event_files));

        JsonValue::Array clips;
        clips.reserve(cfg.audio.clips.size());
        for (const auto& clip : cfg.audio.clips)
        {
            JsonValue c = JsonValue::MakeObject();
            c.Set("id", clip.id);
            c.Set("sound_event", clip.sound_event);
            c.Set("label", clip.label);
            c.Set("volume", clip.volume);
            c.Set("pitch", clip.pitch);
            c.Set("chat_text", clip.chat_text);
            c.Set("toast_title", clip.toast_title);
            c.Set("toast_text", clip.toast_text);
            c.Set("tone", ToString(clip.tone));
            c.Set("team", ToString(clip.team));
            c.Set("bypass_cooldown", clip.bypass_cooldown);
            clips.push_back(std::move(c));
        }
        a.Set("clips", JsonValue(std::move(clips)));
        root.Set("audio", std::move(a));
    }

    {
        JsonValue w = JsonValue::MakeObject();
        w.Set("enabled", cfg.welcome.enabled);
        w.Set("delay_seconds", cfg.welcome.delay_seconds);
        w.Set("mode", cfg.welcome.mode);
        w.Set("title", cfg.welcome.title);
        w.Set("message", cfg.welcome.message);
        w.Set("chat_message", cfg.welcome.chat_message);
        w.Set("tone", ToString(cfg.welcome.tone));
        w.Set("duration_seconds", cfg.welcome.duration_seconds);
        w.Set("sound_event", cfg.welcome.sound_event);
        w.Set("motd_title", cfg.welcome.motd_title);

        JsonValue::Array sections;
        sections.reserve(cfg.welcome.motd_sections.size());
        for (const auto& sec : cfg.welcome.motd_sections)
        {
            JsonValue o = JsonValue::MakeObject();
            o.Set("title", sec.title);
            o.Set("body", sec.body);
            o.Set("localized_title", EncodeStringMap(sec.localized_title));
            o.Set("localized_body", EncodeStringMap(sec.localized_body));
            sections.push_back(std::move(o));
        }
        w.Set("motd_sections", JsonValue(std::move(sections)));

        w.Set("public_join_enabled", cfg.welcome.public_join_enabled);
        w.Set("public_join_mode", cfg.welcome.public_join_mode);
        w.Set("public_join_message", cfg.welcome.public_join_message);
        w.Set("public_leave_enabled", cfg.welcome.public_leave_enabled);
        w.Set("public_leave_mode", cfg.welcome.public_leave_mode);
        w.Set("public_leave_message", cfg.welcome.public_leave_message);
        root.Set("welcome", std::move(w));
    }

    {
        JsonValue c = JsonValue::MakeObject();
        c.Set("enabled", cfg.changelog.enabled);
        c.Set("current_version", cfg.changelog.current_version);
        c.Set("notify_on_join", cfg.changelog.notify_on_join);
        c.Set("notify_delay_seconds", cfg.changelog.notify_delay_seconds);
        c.Set("notify_title", cfg.changelog.notify_title);
        c.Set("notify_message", cfg.changelog.notify_message);
        c.Set("tone", ToString(cfg.changelog.tone));

        JsonValue::Array entries;
        entries.reserve(cfg.changelog.entries.size());
        for (const auto& entry : cfg.changelog.entries)
        {
            JsonValue o = JsonValue::MakeObject();
            o.Set("version", entry.version);
            o.Set("date", entry.date);
            o.Set("title", entry.title);
            o.Set("items", EncodeStringArray(entry.items));
            entries.push_back(std::move(o));
        }
        c.Set("entries", JsonValue(std::move(entries)));
        root.Set("changelog", std::move(c));
    }

    {
        JsonValue bc = JsonValue::MakeObject();
        bc.Set("enabled", cfg.broadcasts.enabled);
        bc.Set("mode", cfg.broadcasts.mode);
        bc.Set("interval_seconds", cfg.broadcasts.interval_seconds);
        bc.Set("initial_delay_seconds", cfg.broadcasts.initial_delay_seconds);
        bc.Set("skip_when_empty", cfg.broadcasts.skip_when_empty);

        JsonValue::Array entries;
        entries.reserve(cfg.broadcasts.entries.size());
        for (const auto& entry : cfg.broadcasts.entries)
            entries.push_back(EncodeBroadcastEntry(entry));
        bc.Set("entries", JsonValue(std::move(entries)));
        root.Set("broadcasts", std::move(bc));
    }

    {
        JsonValue f = JsonValue::MakeObject();
        f.Set("enabled", cfg.feedback.enabled);
        f.Set("auto_trigger_before_map_end", cfg.feedback.auto_trigger_before_map_end);
        f.Set("trigger_before_map_end_seconds", cfg.feedback.trigger_before_map_end_seconds);
        f.Set("duration_seconds", cfg.feedback.duration_seconds);
        f.Set("question", cfg.feedback.question);
        f.Set("options", EncodeStringArray(cfg.feedback.options));
        f.Set("map_ending_notice_enabled", cfg.feedback.map_ending_notice_enabled);
        f.Set("map_ending_notice_seconds", cfg.feedback.map_ending_notice_seconds);
        f.Set("map_ending_notice_text", cfg.feedback.map_ending_notice_text);
        f.Set("post_to_discord", cfg.feedback.post_to_discord);
        root.Set("feedback", std::move(f));
    }

    {
        JsonValue d = JsonValue::MakeObject();
        d.Set("enabled", cfg.discord.enabled);
        d.Set("webhook_url", cfg.discord.webhook_url);
        d.Set("bot_username", cfg.discord.bot_username);
        d.Set("avatar_url", cfg.discord.avatar_url);
        d.Set("send_admin_broadcasts", cfg.discord.send_admin_broadcasts);
        d.Set("send_poll_results", cfg.discord.send_poll_results);
        d.Set("send_feedback_summaries", cfg.discord.send_feedback_summaries);
        d.Set("timeout_seconds", cfg.discord.timeout_seconds);
        root.Set("discord", std::move(d));
    }

    {
        JsonValue cmd = JsonValue::MakeObject();
        cmd.Set("admin_permission", cfg.commands.admin_permission);
        cmd.Set("adverts", cfg.commands.adverts);
        cmd.Set("duyuru", cfg.commands.duyuru);
        cmd.Set("pillduyuru", cfg.commands.pillduyuru);
        cmd.Set("sesliduyuru", cfg.commands.sesliduyuru);
        cmd.Set("gerisayim", cfg.commands.gerisayim);
        cmd.Set("anket", cfg.commands.anket);
        cmd.Set("oy", cfg.commands.oy);
        cmd.Set("nabiz", cfg.commands.nabiz);
        cmd.Set("yenilikler", cfg.commands.yenilikler);
        cmd.Set("hosgeldin", cfg.commands.hosgeldin);
        cmd.Set("inbox", cfg.commands.inbox);
        cmd.Set("inbox_alias", cfg.commands.inbox_alias);
        cmd.Set("bildirimler", cfg.commands.bildirimler);
        cmd.Set("sessizmod", cfg.commands.sessizmod);
        cmd.Set("duyurukapat", cfg.commands.duyurukapat);
        cmd.Set("duyuruac", cfg.commands.duyuruac);
        cmd.Set("sonrakiduyuru", cfg.commands.sonrakiduyuru);
        cmd.Set("kisayollar", cfg.commands.kisayollar);
        cmd.Set("advertsystem_reload", cfg.commands.advertsystem_reload);
        root.Set("commands", std::move(cmd));
    }

    {
        JsonValue::Array presets;
        presets.reserve(cfg.quick_presets.size());
        for (const auto& p : cfg.quick_presets)
        {
            JsonValue o = JsonValue::MakeObject();
            o.Set("id", p.id);
            o.Set("label", p.label);
            o.Set("channel", ToString(p.channel));
            o.Set("tone", ToString(p.tone));
            o.Set("title", p.title);
            o.Set("text", p.text);
            o.Set("badge", p.badge);
            o.Set("duration_seconds", p.duration_seconds);
            o.Set("countdown_seconds", p.countdown_seconds);
            o.Set("sound_event", p.sound_event);
            presets.push_back(std::move(o));
        }
        root.Set("quick_presets", JsonValue(std::move(presets)));
    }

    {
        JsonValue::Array targets;
        targets.reserve(cfg.countdown_targets.size());
        for (const auto& t : cfg.countdown_targets)
        {
            JsonValue o = JsonValue::MakeObject();
            o.Set("id", t.id);
            o.Set("label", t.label);
            o.Set("target_epoch_utc", t.target_epoch_utc);
            o.Set("target_utc", t.target_utc);
            o.Set("finished_text", t.finished_text);
            targets.push_back(std::move(o));
        }
        root.Set("countdown_targets", JsonValue(std::move(targets)));
    }

    return MiniJson::Stringify(root, pretty);
}

bool JsonCodec::DecodeConfig(const std::string& jsonText, AdvertConfig& outCfg, std::vector<std::string>& outWarnings)
{
    outWarnings.clear();

    JsonValue root;
    std::string parseErr;
    if (!MiniJson::Parse(jsonText, root, &parseErr))
    {
        outWarnings.push_back("Failed to parse config JSON: " + parseErr);
        return false;
    }
    if (!root.IsObject())
    {
        outWarnings.push_back("Config root must be a JSON object");
        return false;
    }

    outCfg = CreateDefaultConfig();
    outCfg.schema_version = root.GetInt("schema_version", outCfg.schema_version);

    if (const JsonValue* g = FindObjectSection(root, "general", outWarnings))
    {
        auto& dst = outCfg.general;
        dst.enabled = g->GetBool("enabled", dst.enabled);
        dst.enable_prefix = g->GetBool("enable_prefix", dst.enable_prefix);
        dst.prefix = g->GetString("prefix", dst.prefix);
        dst.server_name_override = g->GetString("server_name_override", dst.server_name_override);
        dst.server_domain = g->GetString("server_domain", dst.server_domain);
        dst.discord_invite = g->GetString("discord_invite", dst.discord_invite);
        dst.website_url = g->GetString("website_url", dst.website_url);
        dst.default_language = g->GetString("default_language", dst.default_language);
        dst.skip_bots = g->GetBool("skip_bots", dst.skip_bots);
        dst.quiet_mode = g->GetBool("quiet_mode", dst.quiet_mode);
        dst.snapshot_interval_seconds = g->GetInt("snapshot_interval_seconds", dst.snapshot_interval_seconds);
        dst.log_to_console = g->GetBool("log_to_console", dst.log_to_console);
        dst.debug = g->GetBool("debug", dst.debug);
    }

    if (const JsonValue* h = FindObjectSection(root, "hud", outWarnings))
    {
        auto& dst = outCfg.hud;
        dst.prefer_custom_hud = h->GetBool("prefer_custom_hud", dst.prefer_custom_hud);
        dst.fallback_to_chat_when_hud_hidden = h->GetBool("fallback_to_chat_when_hud_hidden", dst.fallback_to_chat_when_hud_hidden);
        dst.show_brand_corner = h->GetBool("show_brand_corner", dst.show_brand_corner);
        dst.brand_title = h->GetString("brand_title", dst.brand_title);
        dst.brand_mode = h->GetString("brand_mode", dst.brand_mode);
        dst.brand_meta_template = h->GetString("brand_meta_template", dst.brand_meta_template);
        dst.enable_live_ticker = h->GetBool("enable_live_ticker", dst.enable_live_ticker);
        ReadEnumField(*h, "ticker_visibility", dst.ticker_visibility, TryParseVisibility, "hud", outWarnings);
        dst.ticker_rotate_seconds = h->GetInt("ticker_rotate_seconds", dst.ticker_rotate_seconds);
        dst.ticker_badge = h->GetString("ticker_badge", dst.ticker_badge);
        dst.ticker_right_template = h->GetString("ticker_right_template", dst.ticker_right_template);
        DecodeStringArrayField(*h, "ticker_items", dst.ticker_items, "hud", outWarnings);
        dst.default_toast_duration_seconds = h->GetFloat("default_toast_duration_seconds", dst.default_toast_duration_seconds);
        dst.default_pill_duration_seconds = h->GetFloat("default_pill_duration_seconds", dst.default_pill_duration_seconds);
        dst.default_prompt_duration_seconds = h->GetFloat("default_prompt_duration_seconds", dst.default_prompt_duration_seconds);
        dst.poll_use_mouse = h->GetBool("poll_use_mouse", dst.poll_use_mouse);
        dst.enable_metric_widget = h->GetBool("enable_metric_widget", dst.enable_metric_widget);
        ReadEnumField(*h, "metric_visibility", dst.metric_visibility, TryParseVisibility, "hud", outWarnings);
        dst.metric_eyebrow = h->GetString("metric_eyebrow", dst.metric_eyebrow);
        dst.metric_value_template = h->GetString("metric_value_template", dst.metric_value_template);
        dst.metric_unit = h->GetString("metric_unit", dst.metric_unit);
        dst.metric_label = h->GetString("metric_label", dst.metric_label);
        dst.metric_sub_template = h->GetString("metric_sub_template", dst.metric_sub_template);
        dst.metric_refresh_seconds = h->GetInt("metric_refresh_seconds", dst.metric_refresh_seconds);
        dst.enable_keyhints_widget = h->GetBool("enable_keyhints_widget", dst.enable_keyhints_widget);
        ReadEnumField(*h, "keyhints_visibility", dst.keyhints_visibility, TryParseVisibility, "hud", outWarnings);
        dst.keyhints_title = h->GetString("keyhints_title", dst.keyhints_title);
        if (const JsonValue* kh = h->Find("keyhints_items"))
        {
            if (kh->IsArray())
                DecodeKeyHintItems(*kh, dst.keyhints_items, "hud.keyhints_items", &outWarnings);
            else
                outWarnings.push_back("hud: field 'keyhints_items' must be an array");
        }
        dst.enable_quick_grid = h->GetBool("enable_quick_grid", dst.enable_quick_grid);
        dst.quick_grid_eyebrow = h->GetString("quick_grid_eyebrow", dst.quick_grid_eyebrow);
        dst.quick_grid_title = h->GetString("quick_grid_title", dst.quick_grid_title);
        dst.quick_grid_hint = h->GetString("quick_grid_hint", dst.quick_grid_hint);
        if (const JsonValue* tiles = h->Find("quick_grid_tiles"))
        {
            if (tiles->IsArray())
                DecodeQuickGridTiles(*tiles, dst.quick_grid_tiles, "hud.quick_grid_tiles", &outWarnings);
            else
                outWarnings.push_back("hud: field 'quick_grid_tiles' must be an array");
        }
    }

    if (const JsonValue* b = FindObjectSection(root, "budget", outWarnings))
    {
        auto& dst = outCfg.budget;
        dst.max_toasts_per_minute = b->GetInt("max_toasts_per_minute", dst.max_toasts_per_minute);
        dst.max_prompts_per_5min = b->GetInt("max_prompts_per_5min", dst.max_prompts_per_5min);
        dst.coalesce_window_seconds = b->GetInt("coalesce_window_seconds", dst.coalesce_window_seconds);
        dst.combat_safe_seconds = b->GetInt("combat_safe_seconds", dst.combat_safe_seconds);
        dst.deferred_max_queue_per_player = b->GetInt("deferred_max_queue_per_player", dst.deferred_max_queue_per_player);
        dst.deferred_default_ttl_seconds = b->GetInt("deferred_default_ttl_seconds", dst.deferred_default_ttl_seconds);
        dst.join_flood_guard_seconds = b->GetInt("join_flood_guard_seconds", dst.join_flood_guard_seconds);
    }

    if (const JsonValue* s = FindObjectSection(root, "sound", outWarnings))
    {
        auto& dst = outCfg.sound;
        dst.enable_sounds = s->GetBool("enable_sounds", dst.enable_sounds);
        dst.sound_cooldown_seconds = s->GetInt("sound_cooldown_seconds", dst.sound_cooldown_seconds);
        dst.default_toast_sound = s->GetString("default_toast_sound", dst.default_toast_sound);
        dst.default_pill_sound = s->GetString("default_pill_sound", dst.default_pill_sound);
        dst.default_announce_sound = s->GetString("default_announce_sound", dst.default_announce_sound);
        dst.default_prompt_sound = s->GetString("default_prompt_sound", dst.default_prompt_sound);
        dst.default_poll_sound = s->GetString("default_poll_sound", dst.default_poll_sound);
        dst.default_countdown_tick_sound = s->GetString("default_countdown_tick_sound", dst.default_countdown_tick_sound);
        dst.default_countdown_finish_sound = s->GetString("default_countdown_finish_sound", dst.default_countdown_finish_sound);
        dst.default_volume = s->GetFloat("default_volume", dst.default_volume);
        dst.default_pitch = s->GetFloat("default_pitch", dst.default_pitch);
    }

    if (const JsonValue* a = FindObjectSection(root, "audio", outWarnings))
    {
        auto& dst = outCfg.audio;
        dst.enabled = a->GetBool("enabled", dst.enabled);
        dst.default_volume = a->GetFloat("default_volume", dst.default_volume);
        dst.default_pitch = a->GetFloat("default_pitch", dst.default_pitch);
        DecodeStringArrayField(*a, "precache_sound_event_files", dst.precache_sound_event_files, "audio", outWarnings);
        if (const JsonValue* clipsVal = a->Find("clips"))
        {
            if (!clipsVal->IsArray())
            {
                outWarnings.push_back("audio: field 'clips' must be an array");
            }
            else
            {
                dst.clips.clear();
                for (const auto& elem : clipsVal->AsArray())
                {
                    if (!elem.IsObject())
                    {
                        outWarnings.push_back("audio.clips: element must be an object");
                        continue;
                    }
                    AudioClipConfig clip;
                    clip.id = elem.GetString("id");
                    clip.sound_event = elem.GetString("sound_event");
                    clip.label = elem.GetString("label");
                    clip.volume = elem.GetFloat("volume", clip.volume);
                    clip.pitch = elem.GetFloat("pitch", clip.pitch);
                    clip.chat_text = elem.GetString("chat_text");
                    clip.toast_title = elem.GetString("toast_title");
                    clip.toast_text = elem.GetString("toast_text");
                    ReadEnumField(elem, "tone", clip.tone, TryParseTone, "audio.clips", outWarnings);
                    ReadEnumField(elem, "team", clip.team, TryParseTargetTeam, "audio.clips", outWarnings);
                    clip.bypass_cooldown = elem.GetBool("bypass_cooldown", clip.bypass_cooldown);
                    dst.clips.push_back(std::move(clip));
                }
            }
        }
    }

    if (const JsonValue* w = FindObjectSection(root, "welcome", outWarnings))
    {
        auto& dst = outCfg.welcome;
        dst.enabled = w->GetBool("enabled", dst.enabled);
        dst.delay_seconds = w->GetInt("delay_seconds", dst.delay_seconds);
        dst.mode = w->GetString("mode", dst.mode);
        dst.title = w->GetString("title", dst.title);
        dst.message = w->GetString("message", dst.message);
        dst.chat_message = w->GetString("chat_message", dst.chat_message);
        ReadEnumField(*w, "tone", dst.tone, TryParseTone, "welcome", outWarnings);
        dst.duration_seconds = w->GetFloat("duration_seconds", dst.duration_seconds);
        dst.sound_event = w->GetString("sound_event", dst.sound_event);
        dst.motd_title = w->GetString("motd_title", dst.motd_title);

        if (const JsonValue* secVal = w->Find("motd_sections"))
        {
            if (!secVal->IsArray())
            {
                outWarnings.push_back("welcome: field 'motd_sections' must be an array");
            }
            else
            {
                dst.motd_sections.clear();
                for (const auto& elem : secVal->AsArray())
                {
                    if (!elem.IsObject())
                    {
                        outWarnings.push_back("welcome.motd_sections: element must be an object");
                        continue;
                    }
                    MotdSection sec;
                    sec.title = elem.GetString("title");
                    sec.body = elem.GetString("body");
                    DecodeStringMapField(elem, "localized_title", sec.localized_title, "welcome.motd_sections", outWarnings);
                    DecodeStringMapField(elem, "localized_body", sec.localized_body, "welcome.motd_sections", outWarnings);
                    dst.motd_sections.push_back(std::move(sec));
                }
            }
        }

        dst.public_join_enabled = w->GetBool("public_join_enabled", dst.public_join_enabled);
        dst.public_join_mode = w->GetString("public_join_mode", dst.public_join_mode);
        dst.public_join_message = w->GetString("public_join_message", dst.public_join_message);
        dst.public_leave_enabled = w->GetBool("public_leave_enabled", dst.public_leave_enabled);
        dst.public_leave_mode = w->GetString("public_leave_mode", dst.public_leave_mode);
        dst.public_leave_message = w->GetString("public_leave_message", dst.public_leave_message);
    }

    if (const JsonValue* c = FindObjectSection(root, "changelog", outWarnings))
    {
        auto& dst = outCfg.changelog;
        dst.enabled = c->GetBool("enabled", dst.enabled);
        dst.current_version = c->GetString("current_version", dst.current_version);
        dst.notify_on_join = c->GetBool("notify_on_join", dst.notify_on_join);
        dst.notify_delay_seconds = c->GetInt("notify_delay_seconds", dst.notify_delay_seconds);
        dst.notify_title = c->GetString("notify_title", dst.notify_title);
        dst.notify_message = c->GetString("notify_message", dst.notify_message);
        ReadEnumField(*c, "tone", dst.tone, TryParseTone, "changelog", outWarnings);

        if (const JsonValue* entriesVal = c->Find("entries"))
        {
            if (!entriesVal->IsArray())
            {
                outWarnings.push_back("changelog: field 'entries' must be an array");
            }
            else
            {
                dst.entries.clear();
                for (const auto& elem : entriesVal->AsArray())
                {
                    if (!elem.IsObject())
                    {
                        outWarnings.push_back("changelog.entries: element must be an object");
                        continue;
                    }
                    ChangelogEntry entry;
                    entry.version = elem.GetString("version");
                    entry.date = elem.GetString("date");
                    entry.title = elem.GetString("title");
                    DecodeStringArrayField(elem, "items", entry.items, "changelog.entries", outWarnings);
                    dst.entries.push_back(std::move(entry));
                }
            }
        }
    }

    if (const JsonValue* bc = FindObjectSection(root, "broadcasts", outWarnings))
    {
        auto& dst = outCfg.broadcasts;
        dst.enabled = bc->GetBool("enabled", dst.enabled);
        dst.mode = bc->GetString("mode", dst.mode);
        dst.interval_seconds = bc->GetInt("interval_seconds", dst.interval_seconds);
        dst.initial_delay_seconds = bc->GetInt("initial_delay_seconds", dst.initial_delay_seconds);
        dst.skip_when_empty = bc->GetBool("skip_when_empty", dst.skip_when_empty);

        if (const JsonValue* entriesVal = bc->Find("entries"))
        {
            if (!entriesVal->IsArray())
            {
                outWarnings.push_back("broadcasts: field 'entries' must be an array");
            }
            else
            {
                dst.entries.clear();
                for (const auto& elem : entriesVal->AsArray())
                {
                    if (!elem.IsObject())
                    {
                        outWarnings.push_back("broadcasts.entries: element must be an object");
                        continue;
                    }
                    dst.entries.push_back(DecodeBroadcastEntry(elem, outWarnings));
                }
            }
        }
    }

    if (const JsonValue* f = FindObjectSection(root, "feedback", outWarnings))
    {
        auto& dst = outCfg.feedback;
        dst.enabled = f->GetBool("enabled", dst.enabled);
        dst.auto_trigger_before_map_end = f->GetBool("auto_trigger_before_map_end", dst.auto_trigger_before_map_end);
        dst.trigger_before_map_end_seconds = f->GetInt("trigger_before_map_end_seconds", dst.trigger_before_map_end_seconds);
        dst.duration_seconds = f->GetInt("duration_seconds", dst.duration_seconds);
        dst.question = f->GetString("question", dst.question);
        DecodeStringArrayField(*f, "options", dst.options, "feedback", outWarnings);
        dst.map_ending_notice_enabled = f->GetBool("map_ending_notice_enabled", dst.map_ending_notice_enabled);
        dst.map_ending_notice_seconds = f->GetInt("map_ending_notice_seconds", dst.map_ending_notice_seconds);
        dst.map_ending_notice_text = f->GetString("map_ending_notice_text", dst.map_ending_notice_text);
        dst.post_to_discord = f->GetBool("post_to_discord", dst.post_to_discord);
    }

    if (const JsonValue* d = FindObjectSection(root, "discord", outWarnings))
    {
        auto& dst = outCfg.discord;
        dst.enabled = d->GetBool("enabled", dst.enabled);
        dst.webhook_url = d->GetString("webhook_url", dst.webhook_url);
        dst.bot_username = d->GetString("bot_username", dst.bot_username);
        dst.avatar_url = d->GetString("avatar_url", dst.avatar_url);
        dst.send_admin_broadcasts = d->GetBool("send_admin_broadcasts", dst.send_admin_broadcasts);
        dst.send_poll_results = d->GetBool("send_poll_results", dst.send_poll_results);
        dst.send_feedback_summaries = d->GetBool("send_feedback_summaries", dst.send_feedback_summaries);
        dst.timeout_seconds = d->GetInt("timeout_seconds", dst.timeout_seconds);
    }

    if (const JsonValue* cmd = FindObjectSection(root, "commands", outWarnings))
    {
        auto& dst = outCfg.commands;
        dst.admin_permission = cmd->GetString("admin_permission", dst.admin_permission);
        dst.adverts = cmd->GetString("adverts", dst.adverts);
        dst.duyuru = cmd->GetString("duyuru", dst.duyuru);
        dst.pillduyuru = cmd->GetString("pillduyuru", dst.pillduyuru);
        dst.sesliduyuru = cmd->GetString("sesliduyuru", dst.sesliduyuru);
        dst.gerisayim = cmd->GetString("gerisayim", dst.gerisayim);
        dst.anket = cmd->GetString("anket", dst.anket);
        dst.oy = cmd->GetString("oy", dst.oy);
        dst.nabiz = cmd->GetString("nabiz", dst.nabiz);
        dst.yenilikler = cmd->GetString("yenilikler", dst.yenilikler);
        dst.hosgeldin = cmd->GetString("hosgeldin", dst.hosgeldin);
        dst.inbox = cmd->GetString("inbox", dst.inbox);
        dst.inbox_alias = cmd->GetString("inbox_alias", dst.inbox_alias);
        dst.bildirimler = cmd->GetString("bildirimler", dst.bildirimler);
        dst.sessizmod = cmd->GetString("sessizmod", dst.sessizmod);
        dst.duyurukapat = cmd->GetString("duyurukapat", dst.duyurukapat);
        dst.duyuruac = cmd->GetString("duyuruac", dst.duyuruac);
        dst.sonrakiduyuru = cmd->GetString("sonrakiduyuru", dst.sonrakiduyuru);
        dst.kisayollar = cmd->GetString("kisayollar", dst.kisayollar);
        dst.advertsystem_reload = cmd->GetString("advertsystem_reload", dst.advertsystem_reload);
    }

    if (const JsonValue* presetsVal = root.Find("quick_presets"))
    {
        if (!presetsVal->IsArray())
        {
            outWarnings.push_back("Config field 'quick_presets' must be an array");
        }
        else
        {
            outCfg.quick_presets.clear();
            for (const auto& elem : presetsVal->AsArray())
            {
                if (!elem.IsObject())
                {
                    outWarnings.push_back("quick_presets: element must be an object");
                    continue;
                }
                QuickPreset p;
                p.id = elem.GetString("id");
                p.label = elem.GetString("label");
                ReadEnumField(elem, "channel", p.channel, TryParseChannel, "quick_presets", outWarnings);
                ReadEnumField(elem, "tone", p.tone, TryParseTone, "quick_presets", outWarnings);
                p.title = elem.GetString("title");
                p.text = elem.GetString("text");
                p.badge = elem.GetString("badge");
                p.duration_seconds = elem.GetFloat("duration_seconds", p.duration_seconds);
                p.countdown_seconds = elem.GetInt("countdown_seconds", p.countdown_seconds);
                p.sound_event = elem.GetString("sound_event");
                outCfg.quick_presets.push_back(std::move(p));
            }
        }
    }

    if (const JsonValue* targetsVal = root.Find("countdown_targets"))
    {
        if (!targetsVal->IsArray())
        {
            outWarnings.push_back("Config field 'countdown_targets' must be an array");
        }
        else
        {
            outCfg.countdown_targets.clear();
            for (const auto& elem : targetsVal->AsArray())
            {
                if (!elem.IsObject())
                {
                    outWarnings.push_back("countdown_targets: element must be an object");
                    continue;
                }
                CountdownTarget t;
                t.id = elem.GetString("id");
                t.label = elem.GetString("label");
                t.target_epoch_utc = elem.GetInt64("target_epoch_utc", 0);
                t.target_utc = elem.GetString("target_utc");
                t.finished_text = elem.GetString("finished_text", t.finished_text);
                outCfg.countdown_targets.push_back(std::move(t));
            }
        }
    }

    return true;
}

std::string JsonCodec::EncodePlayers(const std::map<uint64_t, PlayerPersistentProfile>& players, bool pretty)
{
    JsonValue root = JsonValue::MakeObject();
    for (const auto& [steamId, profile] : players)
    {
        JsonValue p = JsonValue::MakeObject();
        p.Set("hud_enabled", profile.hud_enabled);

        JsonValue::Array muted;
        muted.reserve(profile.muted_categories.size());
        for (const auto cat : profile.muted_categories)
            muted.emplace_back(ToString(cat));
        p.Set("muted_categories", JsonValue(std::move(muted)));

        p.Set("sounds_muted", profile.sounds_muted);
        p.Set("language_override", profile.language_override);
        p.Set("dismissed_ids", EncodeStringArray(profile.dismissed_ids));

        JsonValue snoozed = JsonValue::MakeObject();
        for (const auto& [id, epoch] : profile.snoozed_until_epoch)
            snoozed.Set(id, epoch);
        p.Set("snoozed_until_epoch", std::move(snoozed));

        JsonValue shows = JsonValue::MakeObject();
        for (const auto& [id, count] : profile.lifetime_shows)
            shows.Set(id, count);
        p.Set("lifetime_shows", std::move(shows));

        p.Set("last_seen_changelog_version", profile.last_seen_changelog_version);
        p.Set("total_playtime_minutes", profile.total_playtime_minutes);
        p.Set("session_count", profile.session_count);
        p.Set("last_seen_epoch", profile.last_seen_epoch);

        root.Set(std::to_string(steamId), std::move(p));
    }
    return MiniJson::Stringify(root, pretty);
}

bool JsonCodec::DecodePlayers(const std::string& jsonText, std::map<uint64_t, PlayerPersistentProfile>& outPlayers, std::string& outError)
{
    outError.clear();
    JsonValue root;
    if (!MiniJson::Parse(jsonText, root, &outError))
        return false;
    if (!root.IsObject())
    {
        outError = "players JSON root must be an object";
        return false;
    }

    outPlayers.clear();
    for (const auto& [steamStr, val] : root.AsObject())
    {
        uint64_t steamId = 0;
        const char* begin = steamStr.data();
        const char* end = begin + steamStr.size();
        auto [ptr, ec] = std::from_chars(begin, end, steamId);
        if (ec != std::errc() || ptr != end || steamId == 0)
        {
            outError = "Invalid SteamId64 key in players JSON: " + steamStr;
            return false;
        }
        if (!val.IsObject())
        {
            outError = "Player profile for " + steamStr + " must be an object";
            return false;
        }

        PlayerPersistentProfile profile;
        profile.hud_enabled = val.GetBool("hud_enabled", true);
        if (const JsonValue* mutedVal = val.Find("muted_categories"); mutedVal && mutedVal->IsArray())
        {
            for (const auto& elem : mutedVal->AsArray())
            {
                Category cat = Category::Info;
                if (elem.IsString() && TryParseCategory(elem.AsString(), cat))
                {
                    if (std::find(profile.muted_categories.begin(), profile.muted_categories.end(), cat) == profile.muted_categories.end())
                        profile.muted_categories.push_back(cat);
                }
            }
        }
        profile.sounds_muted = val.GetBool("sounds_muted", false);
        profile.language_override = val.GetString("language_override");
        if (const JsonValue* disVal = val.Find("dismissed_ids"); disVal && disVal->IsArray())
        {
            for (const auto& elem : disVal->AsArray())
            {
                if (elem.IsString())
                    profile.dismissed_ids.push_back(elem.AsString());
            }
        }
        if (const JsonValue* snzVal = val.Find("snoozed_until_epoch"); snzVal && snzVal->IsObject())
        {
            for (const auto& [id, epochVal] : snzVal->AsObject())
            {
                if (epochVal.IsNumber())
                    profile.snoozed_until_epoch[id] = epochVal.AsInt64();
            }
        }
        if (const JsonValue* showsVal = val.Find("lifetime_shows"); showsVal && showsVal->IsObject())
        {
            for (const auto& [id, cntVal] : showsVal->AsObject())
            {
                if (cntVal.IsNumber())
                    profile.lifetime_shows[id] = cntVal.AsInt();
            }
        }
        profile.last_seen_changelog_version = val.GetString("last_seen_changelog_version");
        profile.total_playtime_minutes = val.GetInt("total_playtime_minutes", 0);
        profile.session_count = val.GetInt("session_count", 0);
        profile.last_seen_epoch = val.GetInt64("last_seen_epoch", 0);

        outPlayers.emplace(steamId, std::move(profile));
    }

    return true;
}

std::string JsonCodec::EncodeAnalytics(const AnalyticsData& data, bool pretty)
{
    JsonValue root = JsonValue::MakeObject();
    root.Set("total_deliveries", data.total_deliveries);
    root.Set("total_audio", data.total_audio);
    root.Set("total_polls", data.total_polls);

    JsonValue itemsObj = JsonValue::MakeObject();
    for (const auto& [id, m] : data.items)
    {
        JsonValue o = JsonValue::MakeObject();
        o.Set("impressions", m.impressions);
        o.Set("deferred", m.deferred);
        o.Set("clicks", m.clicks);
        o.Set("dismisses", m.dismisses);
        o.Set("opt_outs_after", m.opt_outs_after);
        o.Set("last_shown_epoch", m.last_shown_epoch);
        itemsObj.Set(id, std::move(o));
    }
    root.Set("items", std::move(itemsObj));

    JsonValue::Array pollsArr;
    pollsArr.reserve(data.poll_history.size());
    for (const auto& p : data.poll_history)
    {
        JsonValue o = JsonValue::MakeObject();
        o.Set("timestamp_epoch", p.timestamp_epoch);
        o.Set("question", p.question);
        o.Set("options", EncodeStringArray(p.options));
        o.Set("counts", EncodeIntArray(p.counts));
        o.Set("total_votes", p.total_votes);
        o.Set("winner_index", p.winner_index);
        o.Set("winner_label", p.winner_label);
        o.Set("is_feedback", p.is_feedback);
        pollsArr.push_back(std::move(o));
    }
    root.Set("poll_history", JsonValue(std::move(pollsArr)));

    JsonValue::Array fbArr;
    fbArr.reserve(data.feedback_history.size());
    for (const auto& f : data.feedback_history)
    {
        JsonValue o = JsonValue::MakeObject();
        o.Set("timestamp_epoch", f.timestamp_epoch);
        o.Set("map_name", f.map_name);
        o.Set("question", f.question);
        o.Set("options", EncodeStringArray(f.options));
        o.Set("counts", EncodeIntArray(f.counts));
        o.Set("total_votes", f.total_votes);
        fbArr.push_back(std::move(o));
    }
    root.Set("feedback_history", JsonValue(std::move(fbArr)));

    return MiniJson::Stringify(root, pretty);
}

bool JsonCodec::DecodeAnalytics(const std::string& jsonText, AnalyticsData& outData, std::string& outError)
{
    outError.clear();
    JsonValue root;
    if (!MiniJson::Parse(jsonText, root, &outError))
        return false;
    if (!root.IsObject())
    {
        outError = "analytics JSON root must be an object";
        return false;
    }

    outData = AnalyticsData{};
    outData.total_deliveries = root.GetInt64("total_deliveries", 0);
    outData.total_audio = root.GetInt64("total_audio", 0);
    outData.total_polls = root.GetInt64("total_polls", 0);

    if (const JsonValue* itemsVal = root.Find("items"); itemsVal && itemsVal->IsObject())
    {
        for (const auto& [id, mVal] : itemsVal->AsObject())
        {
            if (!mVal.IsObject())
                continue;
            AnalyticsItemMetrics m;
            m.impressions = mVal.GetInt64("impressions", 0);
            m.deferred = mVal.GetInt64("deferred", 0);
            m.clicks = mVal.GetInt64("clicks", 0);
            m.dismisses = mVal.GetInt64("dismisses", 0);
            m.opt_outs_after = mVal.GetInt64("opt_outs_after", 0);
            m.last_shown_epoch = mVal.GetInt64("last_shown_epoch", 0);
            outData.items.emplace(id, std::move(m));
        }
    }

    if (const JsonValue* pollsVal = root.Find("poll_history"); pollsVal && pollsVal->IsArray())
    {
        for (const auto& elem : pollsVal->AsArray())
        {
            if (!elem.IsObject())
                continue;
            PollHistoryEntry p;
            p.timestamp_epoch = elem.GetInt64("timestamp_epoch", 0);
            p.question = elem.GetString("question");
            if (const JsonValue* opts = elem.Find("options"); opts && opts->IsArray())
            {
                for (const auto& o : opts->AsArray())
                {
                    if (o.IsString())
                        p.options.push_back(o.AsString());
                }
            }
            if (const JsonValue* cnts = elem.Find("counts"); cnts && cnts->IsArray())
            {
                for (const auto& c : cnts->AsArray())
                {
                    if (c.IsNumber())
                        p.counts.push_back(c.AsInt());
                }
            }
            p.total_votes = elem.GetInt("total_votes", 0);
            p.winner_index = elem.GetInt("winner_index", -1);
            p.winner_label = elem.GetString("winner_label");
            p.is_feedback = elem.GetBool("is_feedback", false);
            outData.poll_history.push_back(std::move(p));
        }
    }

    if (const JsonValue* fbVal = root.Find("feedback_history"); fbVal && fbVal->IsArray())
    {
        for (const auto& elem : fbVal->AsArray())
        {
            if (!elem.IsObject())
                continue;
            FeedbackHistoryEntry f;
            f.timestamp_epoch = elem.GetInt64("timestamp_epoch", 0);
            f.map_name = elem.GetString("map_name");
            f.question = elem.GetString("question");
            if (const JsonValue* opts = elem.Find("options"); opts && opts->IsArray())
            {
                for (const auto& o : opts->AsArray())
                {
                    if (o.IsString())
                        f.options.push_back(o.AsString());
                }
            }
            if (const JsonValue* cnts = elem.Find("counts"); cnts && cnts->IsArray())
            {
                for (const auto& c : cnts->AsArray())
                {
                    if (c.IsNumber())
                        f.counts.push_back(c.AsInt());
                }
            }
            f.total_votes = elem.GetInt("total_votes", 0);
            outData.feedback_history.push_back(std::move(f));
        }
    }

    return true;
}

std::string JsonCodec::EncodeStateSnapshot(const LiveStateSnapshot& snapshot, bool pretty)
{
    JsonValue root = JsonValue::MakeObject();
    root.Set("updated_epoch", snapshot.updated_epoch);
    root.Set("customhud_connected", snapshot.customhud_connected);
    root.Set("quiet_mode", snapshot.quiet_mode);
    root.Set("current_map", snapshot.current_map);
    root.Set("round_phase", ToString(snapshot.round_phase));
    root.Set("online_players", snapshot.online_players);
    root.Set("deferred_queue_size", snapshot.deferred_queue_size);

    {
        JsonValue p = JsonValue::MakeObject();
        p.Set("active", snapshot.active_poll.active);
        p.Set("question", snapshot.active_poll.question);
        p.Set("options", EncodeStringArray(snapshot.active_poll.options));
        p.Set("counts", EncodeIntArray(snapshot.active_poll.counts));
        p.Set("total_votes", snapshot.active_poll.total_votes);
        p.Set("remaining_seconds", snapshot.active_poll.remaining_seconds);
        p.Set("is_feedback", snapshot.active_poll.is_feedback);
        root.Set("active_poll", std::move(p));
    }

    {
        JsonValue c = JsonValue::MakeObject();
        c.Set("active", snapshot.active_countdown.active);
        c.Set("title", snapshot.active_countdown.title);
        c.Set("remaining_seconds", snapshot.active_countdown.remaining_seconds);
        c.Set("total_seconds", snapshot.active_countdown.total_seconds);
        root.Set("active_countdown", std::move(c));
    }

    {
        JsonValue::Array recent;
        recent.reserve(snapshot.recent_deliveries.size());
        for (const auto& r : snapshot.recent_deliveries)
        {
            JsonValue o = JsonValue::MakeObject();
            o.Set("timestamp_epoch", r.timestamp_epoch);
            o.Set("id", r.id);
            o.Set("channel", ToString(r.channel));
            o.Set("tone", ToString(r.tone));
            o.Set("title", r.title);
            o.Set("text", r.text);
            recent.push_back(std::move(o));
        }
        root.Set("recent_deliveries", JsonValue(std::move(recent)));
    }

    return MiniJson::Stringify(root, pretty);
}

bool JsonCodec::DecodePushPayload(const std::string& rawOrBase64, PushPayload& outPayload, std::string& outError)
{
    outError.clear();
    outPayload = PushPayload{};

    const std::string_view trimmed = TrimAscii(rawOrBase64);
    if (trimmed.empty())
    {
        outError = "Push payload is empty";
        return false;
    }

    std::string decodedJson;
    std::string_view jsonView = trimmed;
    if (StartsWithIgnoreCase(trimmed, "base64:"))
    {
        if (!DecodeBase64(trimmed.substr(7), decodedJson, outError))
            return false;
        jsonView = decodedJson;
    }

    JsonValue root;
    std::string parseErr;
    if (!MiniJson::Parse(jsonView, root, &parseErr))
    {
        outError = "Malformed JSON in push payload: " + parseErr;
        return false;
    }
    if (!root.IsObject())
    {
        outError = "Push payload must be a JSON object";
        return false;
    }

    const JsonValue* actionVal = root.Find("action");
    if (!actionVal || !actionVal->IsString() || actionVal->AsString().empty())
    {
        outError = "Push payload requires a non-empty string 'action'";
        return false;
    }

    outPayload.action = actionVal->AsString();
    if (!IsAllowedPushAction(outPayload.action))
    {
        outError = "Unknown push action: " + outPayload.action;
        return false;
    }

    outPayload.title = root.GetString("title");
    outPayload.text = root.GetString("text");
    outPayload.subtitle = root.GetString("subtitle");
    outPayload.badge = root.GetString("badge");
    outPayload.value = root.GetString("value");
    outPayload.tone = ParseTone(root.GetString("tone", "Info"), Tone::Info);
    outPayload.duration_seconds = root.GetFloat("duration_seconds", 6.0f);
    outPayload.seconds = root.GetInt("seconds", 0);
    outPayload.team = ParseTargetTeam(root.GetString("team", "All"), TargetTeam::All);
    outPayload.target_slot = root.GetInt("target_slot", -1);
    outPayload.question = root.GetString("question");

    if (const JsonValue* optsVal = root.Find("options"); optsVal && optsVal->IsArray())
    {
        for (const auto& elem : optsVal->AsArray())
        {
            if (elem.IsString())
                outPayload.options.push_back(elem.AsString());
        }
    }

    outPayload.min_win_percent = root.GetInt("min_win_percent", 0);
    outPayload.clip_id = root.GetString("clip_id");
    outPayload.quiet_mode = root.GetBool("quiet_mode", false);

    if (const JsonValue* itemsVal = root.Find("items"); itemsVal && itemsVal->IsArray())
        DecodeKeyHintItems(*itemsVal, outPayload.items, "push.items", nullptr);

    if (const JsonValue* tilesVal = root.Find("tiles"); tilesVal && tilesVal->IsArray())
        DecodeQuickGridTiles(*tilesVal, outPayload.tiles, "push.tiles", nullptr);

    return true;
}

} // namespace s2m_advertsystem
