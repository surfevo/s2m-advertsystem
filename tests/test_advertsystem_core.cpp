#include "core/advert_types.h"
#include "core/config_models.h"
#include "core/json_codec.h"
#include "core/mini_json.h"
#include "core/player_state.h"
#include "core/text_formatter.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <map>
#include <string>
#include <vector>

using namespace s2m_advertsystem;

namespace
{

int g_failed = 0;
int g_passed = 0;

#define CHECK(cond)                                                       \
    do                                                                    \
    {                                                                     \
        if (!(cond))                                                      \
        {                                                                 \
            std::printf("FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failed;                                                   \
            return;                                                       \
        }                                                                 \
    } while (0)

void TestMiniJsonAndEnums()
{
    std::string err;
    auto doc = MiniJson::Parse(R"({"id":"vip","weight":3,"ok":true,"tags":["a","b"]})", &err);
    CHECK(err.empty() && doc.IsObject());
    CHECK(doc.Get("id").AsString() == "vip");
    CHECK(doc.Get("weight").AsInt() == 3);
    CHECK(doc.Get("ok").AsBool() == true);
    CHECK(doc.Get("tags").AsArray().size() == 2);

    auto roundTrip = MiniJson::Parse(MiniJson::Stringify(doc, true), &err);
    CHECK(err.empty() && roundTrip.Get("id").AsString() == "vip");
    CHECK(!MiniJson::Parse("{broken", &err).IsObject() && !err.empty());

    // UTF-8, escaped quotes, 64-bit integer precision, float, and deterministic sorted keys
    const std::string richRaw = "\xEF\xBB\xBF" R"({"z_key":"Şifa & \"Çıkış\" \u0041 \uD83D\uDE00","a_steam":76561198012345678,"b_ratio":14.25,"empty":[]})";
    auto rich = MiniJson::Parse(richRaw, &err);
    CHECK(err.empty() && rich.IsObject());
    CHECK(rich.Get("a_steam").AsUInt64() == 76561198012345678ULL);
    CHECK(std::fabs(rich.Get("b_ratio").AsDouble() - 14.25) < 0.0001);
    CHECK(rich.Get("empty").IsArray() && rich.Get("empty").AsArray().empty());
    CHECK(rich.Get("missing").IsNull());

    const std::string compact = MiniJson::Stringify(rich, false);
    const size_t posA = compact.find("\"a_steam\"");
    const size_t posB = compact.find("\"b_ratio\"");
    const size_t posE = compact.find("\"empty\"");
    const size_t posZ = compact.find("\"z_key\"");
    CHECK(posZ != std::string::npos && posA < posB && posB < posE && posE < posZ);

    auto richBack = MiniJson::Parse(compact, &err);
    CHECK(err.empty());
    CHECK(richBack.Get("a_steam").AsUInt64() == 76561198012345678ULL);
    CHECK(richBack.Get("z_key").AsString() == rich.Get("z_key").AsString());

    // Integral constructor coverage across distinct C++ integer types
    JsonValue vU32(uint32_t{42U});
    JsonValue vLong(long{-12345L});
    JsonValue vULong(static_cast<unsigned long>(67890UL));
    JsonValue vLL(static_cast<long long>(-9876543210LL));
    JsonValue vULL(static_cast<unsigned long long>(9876543210ULL));
    JsonValue vBool(true);
    CHECK(vU32.IsInteger() && vU32.AsUInt64() == 42ULL);
    CHECK(vLong.IsInteger() && vLong.AsInt64() == -12345LL);
    CHECK(vULong.IsInteger() && vULong.AsUInt64() == 67890ULL);
    CHECK(vLL.IsInteger() && vLL.AsInt64() == -9876543210LL);
    CHECK(vULL.IsInteger() && vULL.AsUInt64() == 9876543210ULL);
    CHECK(vBool.IsBool() && vBool.AsBool() == true);

    // Non-finite and out-of-range double accessors must return defaults safely
    JsonValue vNan(std::numeric_limits<double>::quiet_NaN());
    JsonValue vInf(std::numeric_limits<double>::infinity());
    JsonValue vNegInf(-std::numeric_limits<double>::infinity());
    JsonValue vHuge(1e30);
    JsonValue vNegHuge(-1e30);
    JsonValue vNegDbl(-5.5);
    JsonValue vPow63(9223372036854775808.0);
    JsonValue vPow64(18446744073709551616.0);
    JsonValue vValidDbl(42.5);
    CHECK(vNan.AsInt(-1) == -1 && vNan.AsInt64(-2) == -2 && vNan.AsUInt64(3) == 3);
    CHECK(vInf.AsInt(-1) == -1 && vInf.AsInt64(-2) == -2 && vInf.AsUInt64(3) == 3);
    CHECK(vNegInf.AsInt(-1) == -1 && vNegInf.AsInt64(-2) == -2 && vNegInf.AsUInt64(3) == 3);
    CHECK(vHuge.AsInt(-1) == -1 && vHuge.AsInt64(-2) == -2 && vHuge.AsUInt64(3) == 3);
    CHECK(vNegHuge.AsInt(-1) == -1 && vNegHuge.AsInt64(-2) == -2 && vNegHuge.AsUInt64(3) == 3);
    CHECK(vNegDbl.AsInt() == -5 && vNegDbl.AsInt64() == -5 && vNegDbl.AsUInt64(77) == 77);
    CHECK(vPow63.AsInt64(-9) == -9 && vPow63.AsUInt64() == 9223372036854775808ULL);
    CHECK(vPow64.AsUInt64(99) == 99);
    CHECK(vValidDbl.AsInt() == 42 && vValidDbl.AsInt64() == 42 && vValidDbl.AsUInt64() == 42);

    // Enum parsing & ToString round-trip (case-insensitive)
    CHECK(ParseVisibility("CombatSafe") == Visibility::CombatSafe);
    CHECK(ParseVisibility("combat_safe") == Visibility::CombatSafe);
    CHECK(ParsePriority("Critical") == Priority::Critical);
    CHECK(static_cast<int>(Priority::Low) == 0);
    CHECK(static_cast<int>(Priority::Normal) == 10);
    CHECK(static_cast<int>(Priority::High) == 20);
    CHECK(static_cast<int>(Priority::Urgent) == 30);
    CHECK(static_cast<int>(Priority::Critical) == 40);

    CHECK(ParseTone("gold") == Tone::Gold);
    CHECK(ParseTone("SUCCESS") == Tone::Ok);
    CHECK(ToString(Tone::Gold) == "Gold");
    CHECK(ParseCategory("announcement") == Category::Announcement);
    CHECK(ToString(Category::Announcement) == "Announcement");
    CHECK(ParseTargetTeam("playing") == TargetTeam::Playing);
    CHECK(ToString(TargetTeam::CT) == "CT");
    CHECK(ParseChannel("toast+chat") == Channel::ToastAndChat);
    CHECK(ToString(Channel::ToastAndChat) == "ToastAndChat");
    CHECK(ParseDismissBehavior("dismiss_forever") == DismissBehavior::DismissForever);
    CHECK(ParseMatchPhase("freeze_time") == MatchPhase::FreezeTime);
    CHECK(ParseSkipReason("Deferred") == SkipReason::Deferred);
    CHECK(ParseHudSlotKind("tracker") == HudSlotKind::Tracker);
    CHECK(ToString(HudSlotKind::Stats) == "Stats");
}

void TestConfigCodecRoundTrip()
{
    const AdvertConfig defCfg = CreateDefaultConfig();
    CHECK(!defCfg.broadcasts.entries.empty());
    CHECK(!defCfg.quick_presets.empty());
    CHECK(defCfg.commands.admin_permission == "advertsystem.admin");
    CHECK(defCfg.commands.adverts == "adverts");
    CHECK(defCfg.commands.duyuru == "duyuru");
    CHECK(defCfg.commands.pillduyuru == "pillduyuru");
    CHECK(defCfg.commands.sesliduyuru == "sesliduyuru");
    CHECK(defCfg.commands.gerisayim == "gerisayim");
    CHECK(defCfg.commands.anket == "anket");
    CHECK(defCfg.commands.oy == "oy");
    CHECK(defCfg.commands.nabiz == "nabiz");
    CHECK(defCfg.commands.yenilikler == "yenilikler");
    CHECK(defCfg.commands.hosgeldin == "hosgeldin");
    CHECK(defCfg.commands.inbox == "inbox");
    CHECK(defCfg.commands.bildirimler == "bildirimler");
    CHECK(defCfg.commands.sessizmod == "sessizmod");
    CHECK(defCfg.commands.duyurukapat == "duyurukapat");
    CHECK(defCfg.commands.duyuruac == "duyuruac");
    CHECK(defCfg.commands.sonrakiduyuru == "sonrakiduyuru");
    CHECK(defCfg.commands.kisayollar == "kisayollar");
    CHECK(defCfg.commands.advertsystem_reload == "advertsystem_reload");
    CHECK(defCfg.hud.quick_grid_tiles.size() == 6);
    CHECK(defCfg.broadcasts.entries[0].localized_title.count("tr") == 1);
    CHECK(defCfg.broadcasts.entries[0].localized_title.count("en") == 1);

    const std::string encodedCfg = JsonCodec::EncodeConfig(defCfg, true);
    AdvertConfig decodedCfg;
    std::vector<std::string> warnings;
    CHECK(JsonCodec::DecodeConfig(encodedCfg, decodedCfg, warnings));
    CHECK(warnings.empty());
    CHECK(decodedCfg.commands.admin_permission == "advertsystem.admin");
    CHECK(decodedCfg.broadcasts.entries.size() == defCfg.broadcasts.entries.size());
    CHECK(decodedCfg.broadcasts.entries[0].id == defCfg.broadcasts.entries[0].id);
    CHECK(decodedCfg.broadcasts.entries[0].localized_text.at("en") == defCfg.broadcasts.entries[0].localized_text.at("en"));
    CHECK(decodedCfg.quick_presets.size() == defCfg.quick_presets.size());
    CHECK(decodedCfg.hud.quick_grid_tiles.size() == defCfg.hud.quick_grid_tiles.size());
    CHECK(decodedCfg.budget.max_toasts_per_minute == defCfg.budget.max_toasts_per_minute);

    // Unknown enum value emits warning without failing config load
    AdvertConfig warnCfg;
    CHECK(JsonCodec::DecodeConfig(R"({"welcome":{"tone":"nonexistent_tone"}})", warnCfg, warnings));
    CHECK(!warnings.empty());
    CHECK(warnCfg.welcome.tone == Tone::Ok);

    // Malformed config returns false with warning
    CHECK(!JsonCodec::DecodeConfig("{bad_config", warnCfg, warnings));
    CHECK(!warnings.empty());

    // PlayerPersistentProfile round-trip
    std::map<uint64_t, PlayerPersistentProfile> players;
    PlayerPersistentProfile p1;
    p1.hud_enabled = false;
    p1.muted_categories = {Category::Ad, Category::Social};
    p1.sounds_muted = true;
    p1.language_override = "en";
    p1.dismissed_ids = {"vip_cta"};
    p1.snoozed_until_epoch["discord_community"] = 1800000000LL;
    p1.lifetime_shows["discord_community"] = 7;
    p1.last_seen_changelog_version = "1.0.0";
    p1.total_playtime_minutes = 145;
    p1.session_count = 4;
    p1.last_seen_epoch = 1799900000LL;
    players[76561198012345678ULL] = p1;

    const std::string encodedPlayers = JsonCodec::EncodePlayers(players, true);
    std::map<uint64_t, PlayerPersistentProfile> decodedPlayers;
    std::string err;
    CHECK(JsonCodec::DecodePlayers(encodedPlayers, decodedPlayers, err));
    CHECK(err.empty());
    CHECK(decodedPlayers.size() == 1);
    const auto& dp = decodedPlayers.at(76561198012345678ULL);
    CHECK(dp.hud_enabled == false);
    CHECK(dp.muted_categories.size() == 2);
    CHECK(dp.muted_categories[0] == Category::Ad);
    CHECK(dp.muted_categories[1] == Category::Social);
    CHECK(dp.sounds_muted == true);
    CHECK(dp.language_override == "en");
    CHECK(dp.dismissed_ids.size() == 1 && dp.dismissed_ids[0] == "vip_cta");
    CHECK(dp.snoozed_until_epoch.at("discord_community") == 1800000000LL);
    CHECK(dp.lifetime_shows.at("discord_community") == 7);
    CHECK(dp.last_seen_changelog_version == "1.0.0");
    CHECK(dp.total_playtime_minutes == 145);
    CHECK(dp.session_count == 4);
    CHECK(dp.last_seen_epoch == 1799900000LL);

    // AnalyticsData round-trip & LiveStateSnapshot encoding
    AnalyticsData analytics;
    analytics.total_deliveries = 42;
    analytics.total_audio = 5;
    analytics.total_polls = 2;
    analytics.items["discord_community"] = AnalyticsItemMetrics{20, 3, 4, 1, 0, 1799900100LL};
    analytics.poll_history.push_back(PollHistoryEntry{1799900200LL, "Next map?", {"Mirage", "Inferno"}, {6, 4}, 10, 0, "Mirage", false});
    analytics.feedback_history.push_back(FeedbackHistoryEntry{1799900300LL, "de_mirage", "Pulse?", {"Good", "Bad"}, {8, 1}, 9});

    const std::string encodedAnalytics = JsonCodec::EncodeAnalytics(analytics, true);
    AnalyticsData decodedAnalytics;
    CHECK(JsonCodec::DecodeAnalytics(encodedAnalytics, decodedAnalytics, err));
    CHECK(err.empty());
    CHECK(decodedAnalytics.total_deliveries == 42);
    CHECK(decodedAnalytics.items.at("discord_community").impressions == 20);
    CHECK(decodedAnalytics.poll_history.size() == 1 && decodedAnalytics.poll_history[0].winner_label == "Mirage");
    CHECK(decodedAnalytics.feedback_history.size() == 1 && decodedAnalytics.feedback_history[0].map_name == "de_mirage");

    LiveStateSnapshot snap;
    snap.updated_epoch = 1799900400LL;
    snap.customhud_connected = true;
    snap.quiet_mode = false;
    snap.current_map = "de_mirage";
    snap.round_phase = MatchPhase::LiveRound;
    snap.online_players = 12;
    snap.deferred_queue_size = 3;
    snap.recent_deliveries.push_back(DeliveryRecordSnapshot{1799900390LL, "discord_community", Channel::Toast, Tone::Accent, "Discord", "Join"});
    const std::string snapJson = JsonCodec::EncodeStateSnapshot(snap, false);
    auto snapDoc = MiniJson::Parse(snapJson, &err);
    CHECK(err.empty() && snapDoc.IsObject());
    CHECK(snapDoc.GetString("current_map") == "de_mirage");
    CHECK(snapDoc.GetBool("customhud_connected") == true);
}

void TestPushPayloadMalformedAndBase64()
{
    PushPayload payload;
    std::string err;

    // 1. Valid snake_case JSON (poll with options, items, tiles)
    const std::string pollJson = R"({"action":"poll","question":"Next event?","options":["Surf","Bhop"],"seconds":20,"min_win_percent":60,"team":"Playing"})";
    CHECK(JsonCodec::DecodePushPayload(pollJson, payload, err));
    CHECK(err.empty());
    CHECK(payload.action == "poll");
    CHECK(payload.question == "Next event?");
    CHECK(payload.options.size() == 2 && payload.options[0] == "Surf" && payload.options[1] == "Bhop");
    CHECK(payload.seconds == 20);
    CHECK(payload.min_win_percent == 60);
    CHECK(payload.team == TargetTeam::Playing);

    const std::string gridJson = R"({"action":"quickgrid","title":"Hub","items":[{"key":"!oy","label":"Vote"}],"tiles":[{"id":"t1","icon":"star","title":"VIP","subtitle":"Info","command":"vip","tone":"gold"}]})";
    CHECK(JsonCodec::DecodePushPayload(gridJson, payload, err));
    CHECK(err.empty());
    CHECK(payload.action == "quickgrid");
    CHECK(payload.items.size() == 1 && payload.items[0].key == "!oy" && payload.items[0].label == "Vote");
    CHECK(payload.tiles.size() == 1 && payload.tiles[0].tone == Tone::Gold && payload.tiles[0].command == "vip");

    // 2. Valid base64:<encoded> payload
    const std::string b64Payload = "base64:eyJhY3Rpb24iOiJ0b2FzdCIsInRpdGxlIjoiVklQIiwidGV4dCI6IkFjdGl2ZSIsInRvbmUiOiJnb2xkIiwiZHVyYXRpb25fc2Vjb25kcyI6OC41LCJ0YXJnZXRfc2xvdCI6M30=";
    CHECK(JsonCodec::DecodePushPayload(b64Payload, payload, err));
    CHECK(err.empty());
    CHECK(payload.action == "toast");
    CHECK(payload.title == "VIP");
    CHECK(payload.text == "Active");
    CHECK(payload.tone == Tone::Gold);
    CHECK(std::fabs(payload.duration_seconds - 8.5f) < 0.001f);
    CHECK(payload.target_slot == 3);

    // 3. All 14 allowed actions must succeed
    const char* allowedActions[] = {
        "toast", "pill", "announce", "countdown", "stop_countdown",
        "poll", "stop_poll", "audio", "quiet_mode", "metric",
        "keyhints", "summary", "quickgrid", "nextad"
    };
    for (const char* act : allowedActions)
    {
        const std::string raw = std::string(R"({"action":")") + act + R"("})";
        CHECK(JsonCodec::DecodePushPayload(raw, payload, err));
        CHECK(err.empty());
        CHECK(payload.action == act);
    }

    // 4. Malformed JSON, corrupted Base64, missing/unknown action must return false with non-empty error
    CHECK(!JsonCodec::DecodePushPayload("", payload, err) && !err.empty());
    CHECK(!JsonCodec::DecodePushPayload("{broken", payload, err) && !err.empty());
    CHECK(!JsonCodec::DecodePushPayload("[1,2,3]", payload, err) && !err.empty());
    CHECK(!JsonCodec::DecodePushPayload("base64:", payload, err) && !err.empty());
    CHECK(!JsonCodec::DecodePushPayload("base64:!!!bad!!!", payload, err) && !err.empty());
    CHECK(!JsonCodec::DecodePushPayload("base64:abc", payload, err) && !err.empty());
    CHECK(!JsonCodec::DecodePushPayload("base64:ab=c", payload, err) && !err.empty());
    CHECK(!JsonCodec::DecodePushPayload("base64:====", payload, err) && !err.empty());
    CHECK(!JsonCodec::DecodePushPayload("base64:e30=", payload, err) && !err.empty()); // "{}" missing action
    CHECK(!JsonCodec::DecodePushPayload(R"({"action":"unknown_action"})", payload, err) && !err.empty());
    CHECK(!JsonCodec::DecodePushPayload(R"({"action":"Toast"})", payload, err) && !err.empty());
    CHECK(!JsonCodec::DecodePushPayload(R"({"title":"missing action"})", payload, err) && !err.empty());
}

void TestDeferredQueueTtlAndCoalesce()
{
    // 1. SlotStateTable O(1) bounds, lookup, and 15-item Inbox ring buffer
    SlotStateTable table;
    CHECK(table.Get(-1) == nullptr);
    CHECK(table.Get(64) == nullptr);
    PlayerSlotState* slot = table.Get(5);
    CHECK(slot != nullptr && slot->slot == 5 && !slot->active);

    slot->active = true;
    slot->steam_id64 = 76561198012345678ULL;
    slot->user_id = 17;
    slot->name = "Player5";
    CHECK(table.ActiveCount() == 1);
    CHECK(table.FindBySteamId(76561198012345678ULL) == slot);
    CHECK(table.FindByUserId(17) == slot);

    for (int i = 0; i < 18; ++i)
    {
        InboxRecord rec;
        rec.timestamp_epoch = 1000 + i;
        rec.id = "msg_" + std::to_string(i);
        rec.title = "Title " + std::to_string(i);
        rec.text = "Body " + std::to_string(i);
        slot->PushInbox(rec);
    }
    CHECK(slot->inbox.size() == PlayerSlotState::kMaxInboxRecords);
    CHECK(slot->inbox.front().id == "msg_3");
    CHECK(slot->inbox.back().id == "msg_17");

    // 2. [RF-1] Queuing 8 items with max_queue = 6 bounds queue size to 6
    const int64_t nowMs = 10000;
    for (int i = 0; i < 8; ++i)
    {
        DeferredDelivery item;
        item.entry_id = "ad_" + std::to_string(i);
        item.visibility = Visibility::DeadOrSpec;
        item.priority = Priority::Normal;
        item.title = "T" + std::to_string(i);
        CHECK(slot->EnqueueDeferred("key_" + std::to_string(i), Visibility::DeadOrSpec, 45, nowMs, 6, item));
    }
    CHECK(slot->deferred_queue.size() == 6);
    CHECK(slot->deferred_queue.front().key == "key_2");
    CHECK(slot->deferred_queue.back().key == "key_7");

    // 3. [RF-1] Coalescing matching key increments coalesce_count to 2 and refreshes expires_at_ms
    DeferredDelivery dup;
    dup.entry_id = "ad_5";
    dup.priority = Priority::Normal;
    dup.title = "T5 Updated";
    CHECK(slot->EnqueueDeferred("key_5", Visibility::DeadOrSpec, 60, nowMs + 5000, 6, dup));
    CHECK(slot->deferred_queue.size() == 6);
    bool foundCoalesced = false;
    for (const auto& d : slot->deferred_queue)
    {
        if (d.key == "key_5")
        {
            foundCoalesced = true;
            CHECK(d.coalesce_count == 2);
            CHECK(d.expires_at_ms == nowMs + 5000 + 60000);
            CHECK(d.title == "T5 Updated");
        }
    }
    CHECK(foundCoalesced);

    // 4. [RF-1] TTL sweep drops entries with expires_at_ms <= now_ms, pops only visible ones
    slot->deferred_queue.clear();
    {
        DeferredDelivery expired;
        expired.key = "expired";
        expired.visibility = Visibility::Always;
        expired.expires_at_ms = 20000; // <= 20000 => dropped
        CHECK(slot->EnqueueDeferred(expired, 6));

        DeferredDelivery readyVisible;
        readyVisible.key = "ready_dead";
        readyVisible.visibility = Visibility::DeadOrSpec;
        readyVisible.expires_at_ms = 25000;
        CHECK(slot->EnqueueDeferred(readyVisible, 6));

        DeferredDelivery blockedVisible;
        blockedVisible.key = "still_blocked";
        blockedVisible.visibility = Visibility::FreezeTime;
        blockedVisible.expires_at_ms = 25000;
        CHECK(slot->EnqueueDeferred(blockedVisible, 6));
    }
    auto popped = slot->PopReadyDeferred(20000, MatchPhase::LiveRound, 4.0f, false);
    CHECK(popped.size() == 1);
    CHECK(popped[0].key == "ready_dead");
    CHECK(slot->deferred_queue.size() == 1);
    CHECK(slot->deferred_queue[0].key == "still_blocked");

    // 5. Priority protection: Critical is not evicted by Normal; Low refused against all High
    slot->deferred_queue.clear();
    for (int i = 0; i < 3; ++i)
    {
        DeferredDelivery hi;
        hi.key = "hi_" + std::to_string(i);
        hi.priority = (i == 0) ? Priority::Critical : Priority::High;
        hi.expires_at_ms = 99999;
        CHECK(slot->EnqueueDeferred(hi, 3));
    }
    DeferredDelivery low;
    low.key = "low_item";
    low.priority = Priority::Low;
    low.expires_at_ms = 99999;
    CHECK(!slot->EnqueueDeferred(low, 3));
    CHECK(slot->deferred_queue.size() == 3);
    CHECK(slot->deferred_queue.front().key == "hi_0");

    table.ResetSlot(5);
    CHECK(!slot->active && slot->deferred_queue.empty() && slot->inbox.empty());
}

void TestTextFormatterSinglePassAndSanitize()
{
    TextFormatter fmt;
    fmt.RegisterPlaceholder("clan", []() { return "S2M"; });
    fmt.RegisterPlaceholder(
        "{INJECT}",
        [](const ServerTextContext&, const PlayerSlotState*, const PlayerPersistentProfile*, bool isVip) {
            return isVip ? "VipUser {MAP}" : "Guest {MAP}";
        });
    CHECK(fmt.HasPlaceholder("CLAN"));
    CHECK(fmt.HasPlaceholder("INJECT"));

    ServerTextContext srv;
    srv.map_name = "de_mirage";
    srv.server_name = "Turkiye Arena";
    srv.discord = "discord.gg/s2m";
    srv.players = 14;
    srv.max_players = 24;
    srv.score_t = 7;
    srv.score_ct = 5;
    srv.countdowns["EVENT"] = "02:30";

    PlayerSlotState slot;
    slot.slot = 2;
    slot.steam_id64 = 76561198000000001ULL;
    slot.name = "Bob {MAP} [red]\n<img/>";
    slot.team = 3;
    slot.ping = 28;
    slot.language = "tr";

    PlayerPersistentProfile profile;
    profile.language_override = "en";
    profile.total_playtime_minutes = 90;

    // [RF-5] SanitizePlayerText strips control chars, newlines, and brackets/braces/angle brackets
    const std::string sanitized = TextFormatter::SanitizePlayerText(slot.name);
    CHECK(sanitized.find('\n') == std::string::npos);
    CHECK(sanitized.find('[') == std::string::npos);
    CHECK(sanitized.find(']') == std::string::npos);
    CHECK(sanitized.find('<') == std::string::npos);
    CHECK(sanitized.find('>') == std::string::npos);
    CHECK(sanitized.find('{') == std::string::npos);
    CHECK(sanitized.find('}') == std::string::npos);
    CHECK(sanitized.find("Bob") != std::string::npos);

    // [RF-5] Single-pass Expand: {NAME} never expands {MAP}, external callback output never re-scanned,
    // {MAP} outside expands to "de_mirage", {COUNTDOWN:event} expands to "02:30"
    const std::string expanded = fmt.Expand(
        "{NAME} | {MAP} | {COUNTDOWN:event} | {CLAN} | {INJECT} | {LANG} | {GOLD}Bonus",
        srv,
        &slot,
        &profile,
        true);

    const size_t firstSep = expanded.find(" | ");
    CHECK(firstSep != std::string::npos);
    const std::string expandedNamePart = expanded.substr(0, firstSep);
    CHECK(expandedNamePart.find("de_mirage") == std::string::npos);
    CHECK(expanded.find(" | de_mirage | 02:30 | S2M | VipUser {MAP} | en | {GOLD}Bonus") != std::string::npos);

    // Unregistering removes external placeholder
    fmt.UnregisterPlaceholder("CLAN");
    CHECK(!fmt.HasPlaceholder("CLAN"));
    CHECK(fmt.Expand("{CLAN}", srv) == "{CLAN}");

    // [RF-5] FormatChat converts legacy {GOLD} -> [gold] and prepends prefix when enabled
    const std::string chatWithPrefix = TextFormatter::FormatChat("{GOLD}Alert: {RED}Danger{DEFAULT}", true, "[gold][Duyuru][default]");
    CHECK(chatWithPrefix == "[gold][Duyuru][default] [gold]Alert: [red]Danger[default]");
    const std::string chatNoPrefix = TextFormatter::FormatChat("{GOLD}Alert", false, "[gold][Duyuru][default]");
    CHECK(chatNoPrefix == "[gold]Alert");

    // [RF-5] FormatPanorama strips [red]/<tags>, replaces \n and \\n with " · ", preserves literal [Duyuru], truncates safely
    const std::string panoRaw = "[gold][Duyuru][default] Bob [red]\n<img src='x'/><b>Live</b>\\nEnd";
    const std::string panoClean = TextFormatter::FormatPanorama(panoRaw);
    CHECK(panoClean.find("[red]") == std::string::npos);
    CHECK(panoClean.find("[gold]") == std::string::npos);
    CHECK(panoClean.find("<img") == std::string::npos);
    CHECK(panoClean.find("<b>") == std::string::npos);
    CHECK(panoClean.find('\n') == std::string::npos);
    CHECK(panoClean.find("\\n") == std::string::npos);
    CHECK(panoClean == "[Duyuru] Bob \xC2\xB7 Live \xC2\xB7 End");

    const std::string panoTrunc = TextFormatter::FormatPanorama("123456789012345", 10);
    CHECK(panoTrunc.size() <= 10);
    CHECK(panoTrunc == "1234567...");
}

} // namespace

int main()
{
    auto run = [](const char* name, void (*fn)()) {
        const int prevFail = g_failed;
        fn();
        if (g_failed == prevFail)
        {
            ++g_passed;
            std::printf("[PASS] %s\n", name);
        }
        else
        {
            std::printf("[FAIL] %s\n", name);
        }
    };

    run("MiniJsonAndEnums", TestMiniJsonAndEnums);
    run("ConfigCodecRoundTrip", TestConfigCodecRoundTrip);
    run("PushPayloadMalformedAndBase64", TestPushPayloadMalformedAndBase64);
    run("DeferredQueueTtlAndCoalesce", TestDeferredQueueTtlAndCoalesce);
    run("TextFormatterSinglePassAndSanitize", TestTextFormatterSinglePassAndSanitize);

    std::printf("\nSummary: %d passed, %d failed\n", g_passed, g_failed);
    if (g_failed == 0)
        std::printf("ALL TESTS PASSED\n");
    return g_failed == 0 ? 0 : 1;
}
