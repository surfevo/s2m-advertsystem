#include "core/advert_types.h"
#include "core/config_models.h"
#include "core/interactive_engine.h"
#include "core/json_codec.h"
#include "core/mini_json.h"
#include "core/player_state.h"
#include "core/rule_engine.h"
#include "core/slot_arbitrator.h"
#include "core/text_formatter.h"
#include "storage/persistent_store.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>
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

void TestMapWildcardNegationAndMidnightWindow()
{
    // [RF-2] Glob wildcards ('*', '?'), case-insensitivity, and '!' negation override regardless of order
    CHECK(RuleEngine::MatchesMapRules({}, "de_dust2") == true);
    CHECK(RuleEngine::MatchesMapRules({"de_*", "!de_dust2"}, "de_dust2") == false);
    CHECK(RuleEngine::MatchesMapRules({"!de_dust2", "de_*"}, "de_dust2") == false);
    CHECK(RuleEngine::MatchesMapRules({"de_*", "!de_dust2"}, "de_mirage") == true);
    CHECK(RuleEngine::MatchesMapRules({"DE_*", "!DE_DUST2"}, "de_Mirage") == true);
    CHECK(RuleEngine::MatchesMapRules({"DE_*", "!DE_DUST2"}, "de_Dust2") == false);
    CHECK(RuleEngine::MatchesMapRules({"de_?ust2"}, "de_dust2") == true);
    CHECK(RuleEngine::MatchesMapRules({"de_?ust2"}, "de_ust2") == false);
    CHECK(RuleEngine::MatchesMapRules({"!surf_*"}, "de_mirage") == true);
    CHECK(RuleEngine::MatchesMapRules({"!surf_*"}, "surf_mesa") == false);

    // [RF-2] Midnight wrap-around window 22:00..04:00
    DeliveryRule nightRule;
    nightRule.time_window_start = "22:00";
    nightRule.time_window_end = "04:00";
    CHECK(RuleEngine::MatchesScheduleWindow(nightRule, 1, 23 * 60 + 30, 0) == true);
    CHECK(RuleEngine::MatchesScheduleWindow(nightRule, 1, 1 * 60 + 15, 0) == true);
    CHECK(RuleEngine::MatchesScheduleWindow(nightRule, 1, 14 * 60 + 0, 0) == false);
    CHECK(RuleEngine::MatchesScheduleWindow(nightRule, 1, 22 * 60 + 0, 0) == true);
    CHECK(RuleEngine::MatchesScheduleWindow(nightRule, 1, 4 * 60 + 0, 0) == true);

    // Normal same-day window, days_of_week, weekday parser, and ISO-8601 UTC bounds
    DeliveryRule dayRule;
    dayRule.days_of_week = {1, 5}; // Monday, Friday
    dayRule.time_window_start = "09:00";
    dayRule.time_window_end = "17:00";
    dayRule.start_date_utc = "2026-12-01";
    dayRule.end_date_utc = "2026-12-07T12:00:00Z";

    int64_t dec04Epoch = 0;
    int64_t dec07LateEpoch = 0;
    int64_t nov30Epoch = 0;
    CHECK(RuleEngine::TryParseIso8601Utc("2026-12-04T10:00:00Z", dec04Epoch));
    CHECK(RuleEngine::TryParseIso8601Utc("2026-12-07T18:00:00Z", dec07LateEpoch));
    CHECK(RuleEngine::TryParseIso8601Utc("2026-11-30T23:59:59Z", nov30Epoch));

    CHECK(RuleEngine::MatchesScheduleWindow(dayRule, 1, 12 * 60, dec04Epoch) == true);
    CHECK(RuleEngine::MatchesScheduleWindow(dayRule, 2, 12 * 60, dec04Epoch) == false); // Tuesday not in {1,5}
    CHECK(RuleEngine::MatchesScheduleWindow(dayRule, 1, 18 * 60, dec04Epoch) == false); // Outside 09:00..17:00
    CHECK(RuleEngine::MatchesScheduleWindow(dayRule, 1, 12 * 60, nov30Epoch) == false); // Before start_date_utc
    CHECK(RuleEngine::MatchesScheduleWindow(dayRule, 1, 12 * 60, dec07LateEpoch) == false); // After end_date_utc

    int wd = -1;
    CHECK(RuleEngine::TryParseWeekday("Sunday", wd) && wd == 0);
    CHECK(RuleEngine::TryParseWeekday("mon", wd) && wd == 1);
    CHECK(RuleEngine::TryParseWeekday("FRIDAY", wd) && wd == 5);
    CHECK(!RuleEngine::TryParseWeekday("notaday", wd));

    // CheckGlobalConditions failure reasons
    BroadcastEntry entry;
    entry.id = "global_test";
    entry.rule.min_players = 4;
    entry.rule.max_players = 20;
    entry.rule.min_round = 2;
    entry.rule.max_round = 10;
    entry.rule.maps = {"de_*", "!de_dust2"};

    RuleContext ctx;
    ctx.map_name = "de_mirage";
    ctx.human_players = 10;
    ctx.current_round = 3;

    SkipReason reason = SkipReason::None;
    CHECK(RuleEngine::CheckGlobalConditions(entry, ctx, reason) && reason == SkipReason::None);

    ctx.human_players = 2;
    CHECK(!RuleEngine::CheckGlobalConditions(entry, ctx, reason) && reason == SkipReason::PlayerCount);
    ctx.human_players = 10;

    ctx.current_round = 1;
    CHECK(!RuleEngine::CheckGlobalConditions(entry, ctx, reason) && reason == SkipReason::RoundRange);
    ctx.current_round = 3;

    ctx.map_name = "de_dust2";
    CHECK(!RuleEngine::CheckGlobalConditions(entry, ctx, reason) && reason == SkipReason::MapMismatch);
    ctx.map_name = "de_mirage";

    entry.enabled = false;
    CHECK(!RuleEngine::CheckGlobalConditions(entry, ctx, reason) && reason == SkipReason::Disabled);
}

void TestRuleEngineVisibilityBudgetAndDryRun()
{
    BudgetConfig budget;
    budget.max_toasts_per_minute = 2;
    budget.max_prompts_per_5min = 1;
    budget.combat_safe_seconds = 4;

    RuleContext ctx;
    ctx.map_name = "de_mirage";
    ctx.human_players = 10;
    ctx.current_round = 3;
    ctx.phase = MatchPhase::LiveRound;
    ctx.now_tick_ms = 100'000;
    ctx.now_utc_epoch = 1'799'900'000LL;
    ctx.local_weekday = 3;
    ctx.local_minutes_of_day = 12 * 60;

    BroadcastEntry entry;
    entry.id = "promo_banner";
    entry.category = Category::Ad;
    entry.priority = Priority::Normal;
    entry.channel = Channel::Toast;
    entry.rule.visibility = Visibility::CombatSafe;
    entry.rule.defer_if_blocked = true;

    PlayerSlotState slot;
    slot.active = true;
    slot.slot = 0;
    slot.steam_id64 = 76561198000000010ULL;
    slot.team = 2;
    slot.is_alive = true;
    slot.last_combat_ms = 97'500; // 2500ms ago (< 4000ms)

    // 1. CombatSafe blocks when now_ms - last_combat_ms < 4000 (defer_if_blocked=true -> should_defer=true)
    RuleEvaluation eval = RuleEngine::EvaluateForPlayer(entry, ctx, budget, slot);
    CHECK(!eval.deliver_now && eval.should_defer && eval.reason == SkipReason::Deferred);

    entry.rule.defer_if_blocked = false;
    eval = RuleEngine::EvaluateForPlayer(entry, ctx, budget, slot);
    CHECK(!eval.deliver_now && !eval.should_defer && eval.reason == SkipReason::VisibilityBlocked);
    entry.rule.defer_if_blocked = true;

    // Allows when >= 4000ms
    slot.last_combat_ms = 96'000; // 4000ms ago
    eval = RuleEngine::EvaluateForPlayer(entry, ctx, budget, slot);
    CHECK(eval.deliver_now && !eval.should_defer && eval.reason == SkipReason::None);

    // Allows when player is dead even if last_combat_ms was recent
    slot.last_combat_ms = 99'000;
    slot.is_alive = false;
    eval = RuleEngine::EvaluateForPlayer(entry, ctx, budget, slot);
    CHECK(eval.deliver_now && !eval.should_defer && eval.reason == SkipReason::None);

    // 2. QuietMode & MutedCategories block Normal priority, allow Critical priority
    PlayerPersistentProfile profile;
    profile.muted_categories = {Category::Ad};

    ctx.quiet_mode = true;
    eval = RuleEngine::EvaluateForPlayer(entry, ctx, budget, slot, &profile);
    CHECK(!eval.deliver_now && eval.reason == SkipReason::QuietMode);

    ctx.quiet_mode = false;
    eval = RuleEngine::EvaluateForPlayer(entry, ctx, budget, slot, &profile);
    CHECK(!eval.deliver_now && eval.reason == SkipReason::CategoryMuted);

    // Attention budget exceeded for Normal, bypassed by Critical
    slot.toast_timestamps_ms = {50'000, 80'000}; // 2 within 60s window at now_tick_ms=100'000
    profile.muted_categories.clear();
    eval = RuleEngine::EvaluateForPlayer(entry, ctx, budget, slot, &profile);
    CHECK(!eval.deliver_now && eval.reason == SkipReason::BudgetExceeded);

    // Critical bypasses QuietMode, CategoryMuted, and AttentionBudget
    ctx.quiet_mode = true;
    profile.muted_categories = {Category::Ad};
    entry.priority = Priority::Critical;
    eval = RuleEngine::EvaluateForPlayer(entry, ctx, budget, slot, &profile);
    CHECK(eval.deliver_now && !eval.should_defer && eval.reason == SkipReason::None);

    // Reset for remaining filter checks
    entry.priority = Priority::Normal;
    ctx.quiet_mode = false;
    profile.muted_categories.clear();
    slot.toast_timestamps_ms = {30'000, 80'000}; // 30'000 expired (> 60s ago), only 1 in window

    // Prompt budget check (300s window)
    slot.prompt_timestamps_ms = {ctx.now_tick_ms - 100'000};
    CHECK(!RuleEngine::HasAttentionBudget(slot, Channel::Prompt, budget, ctx.now_tick_ms));
    slot.prompt_timestamps_ms = {ctx.now_tick_ms - 300'000};
    CHECK(RuleEngine::HasAttentionBudget(slot, Channel::Prompt, budget, ctx.now_tick_ms));

    // Team, Permission, Dismissed/Snoozed, Playtime, Cooldown, Session/Lifetime caps
    BroadcastEntry filtered = entry;
    filtered.rule.visibility = Visibility::Always;
    filtered.rule.teams = {TargetTeam::CT};
    eval = RuleEngine::EvaluateForPlayer(filtered, ctx, budget, slot, &profile);
    CHECK(eval.reason == SkipReason::TeamMismatch);

    filtered.rule.teams = {TargetTeam::Playing};
    filtered.rule.require_permission = "vip.access";
    auto permFn = [](uint64_t steamId, const std::string& perm) {
        return steamId == 76561198000000010ULL && perm == "vip.access";
    };
    eval = RuleEngine::EvaluateForPlayer(filtered, ctx, budget, slot, &profile, permFn);
    CHECK(eval.deliver_now);

    filtered.rule.exclude_permission = "vip.access";
    eval = RuleEngine::EvaluateForPlayer(filtered, ctx, budget, slot, &profile, permFn);
    CHECK(eval.reason == SkipReason::PermissionDenied);
    filtered.rule.exclude_permission.clear();

    profile.snoozed_until_epoch[filtered.id] = ctx.now_utc_epoch + 3600;
    eval = RuleEngine::EvaluateForPlayer(filtered, ctx, budget, slot, &profile, permFn);
    CHECK(eval.reason == SkipReason::Snoozed);
    profile.snoozed_until_epoch.clear();

    profile.dismissed_ids.push_back(filtered.id);
    eval = RuleEngine::EvaluateForPlayer(filtered, ctx, budget, slot, &profile, permFn);
    CHECK(eval.reason == SkipReason::Dismissed);
    profile.dismissed_ids.clear();

    filtered.rule.min_playtime_minutes = 60;
    profile.total_playtime_minutes = 45;
    eval = RuleEngine::EvaluateForPlayer(filtered, ctx, budget, slot, &profile, permFn);
    CHECK(eval.reason == SkipReason::PlaytimeRange);
    filtered.rule.min_playtime_minutes = 0;

    filtered.rule.cooldown_per_player_seconds = 30;
    slot.item_cooldown_until_ms[filtered.id] = ctx.now_tick_ms + 5000;
    eval = RuleEngine::EvaluateForPlayer(filtered, ctx, budget, slot, &profile, permFn);
    CHECK(eval.reason == SkipReason::Cooldown);
    slot.item_cooldown_until_ms.clear();

    filtered.rule.max_shows_per_session = 2;
    slot.item_session_shows[filtered.id] = 2;
    eval = RuleEngine::EvaluateForPlayer(filtered, ctx, budget, slot, &profile, permFn);
    CHECK(eval.reason == SkipReason::SessionCap);
    slot.item_session_shows.clear();

    filtered.rule.max_shows_lifetime = 3;
    profile.lifetime_shows[filtered.id] = 3;
    eval = RuleEngine::EvaluateForPlayer(filtered, ctx, budget, slot, &profile, permFn);
    CHECK(eval.reason == SkipReason::LifetimeCap);
    profile.lifetime_shows.clear();

    // 3. SimulateBroadcast dry-run across active slots without mutating state
    SlotStateTable table;
    std::map<uint64_t, PlayerPersistentProfile> profiles;

    // Slot 0: eligible (dead)
    auto* s0 = table.Get(0);
    s0->active = true;
    s0->steam_id64 = 1001ULL;
    s0->team = 2;
    s0->is_alive = false;

    // Slot 1: deferred (alive, in recent combat)
    auto* s1 = table.Get(1);
    s1->active = true;
    s1->steam_id64 = 1002ULL;
    s1->team = 3;
    s1->is_alive = true;
    s1->last_combat_ms = 99'000;

    // Slot 2: muted category
    auto* s2 = table.Get(2);
    s2->active = true;
    s2->steam_id64 = 1003ULL;
    s2->team = 2;
    s2->is_alive = false;
    profiles[1003ULL].muted_categories = {Category::Ad};

    // Slot 3: budget exceeded
    auto* s3 = table.Get(3);
    s3->active = true;
    s3->steam_id64 = 1004ULL;
    s3->team = 3;
    s3->is_alive = false;
    s3->toast_timestamps_ms = {80'000, 90'000};

    const DryRunReport report = RuleEngine::SimulateBroadcast(entry, ctx, budget, table, profiles);
    CHECK(report.item_id == entry.id);
    CHECK(report.eligible_count == 1);
    CHECK(report.deferred_count == 1);
    CHECK(report.skip_counts.at(SkipReason::Deferred) == 1);
    CHECK(report.skip_counts.at(SkipReason::CategoryMuted) == 1);
    CHECK(report.skip_counts.at(SkipReason::BudgetExceeded) == 1);
    CHECK(s0->toast_timestamps_ms.empty() && s1->deferred_queue.empty());

    const std::string summary = report.FormatSummary();
    CHECK(summary.find("promo_banner") != std::string::npos);
    CHECK(summary.find("eligible=1") != std::string::npos);
    CHECK(summary.find("deferred=1") != std::string::npos);
}

void TestInteractivePollAndCountdown()
{
    // 1. PollState: inactive rejection, duration clamp, blank filter, 4-option cap, and fallback
    PollState poll;
    CHECK(!poll.IsActive());
    auto inactiveVote = poll.CastVote(1001ULL, 0, 1, 1000);
    CHECK(!inactiveVote.accepted && inactiveVote.error_key == "poll_inactive");

    PollRequest fallbackReq;
    fallbackReq.question = "  Restart server?  ";
    fallbackReq.duration_seconds = 3; // clamps to 10
    fallbackReq.options = {{"   ", "cmd0"}, {"OnlyOne", "cmd1"}};
    poll.Start(fallbackReq, 10'000);
    CHECK(poll.IsActive());
    CHECK(poll.Question() == "Restart server?");
    CHECK(poll.RemainingSeconds(10'000) == 10);
    CHECK(poll.OptionCount() == 2);
    CHECK(poll.OptionLabels()[0] == "Evet" && poll.OptionLabels()[1] == "Hayir");
    auto emptyFinish = poll.Finish();
    CHECK(!poll.IsActive());
    CHECK(!emptyFinish.had_winner && !emptyFinish.is_tie && emptyFinish.total_votes == 0 && emptyFinish.winner_command.empty());

    // 2. Cap at 4 options (ignoring blanks), vote replacement by steamId & slot, and min_win_percent gating
    PollRequest req;
    req.eyebrow = "  ANKET  ";
    req.question = "  Next map?  ";
    req.duration_seconds = 400; // clamps to 180
    req.min_win_percent = 60.0f;
    req.options = {
        {"", "skip_blank"},
        {"Mirage", "map de_mirage"},
        {"Inferno", "map de_inferno"},
        {"Nuke", "map de_nuke"},
        {"Dust2", "map de_dust2"},
        {"Ancient", "map de_ancient"}
    };
    const int64_t pollStart = 50'000;
    poll.Start(req, pollStart);
    CHECK(poll.IsActive());
    CHECK(poll.Eyebrow() == "ANKET");
    CHECK(poll.RemainingSeconds(pollStart) == 180);
    CHECK(poll.OptionCount() == 4);
    CHECK(poll.OptionLabels()[0] == "Mirage");
    CHECK(poll.OptionLabels()[3] == "Dust2"); // 5th valid option ("Ancient") capped out

    // Invalid option and expired checks
    CHECK(!poll.CastVote(1001ULL, 0, 0, pollStart + 1000).accepted);
    CHECK(!poll.CastVote(1001ULL, 0, 5, pollStart + 1000).accepted);
    CHECK(!poll.CastVote(1001ULL, 0, 1, pollStart + 180'000).accepted);
    CHECK(poll.IsExpired(pollStart + 180'000));

    // Player 1001 votes option 1 (Mirage), then switches to option 2 (Inferno)
    auto v1 = poll.CastVote(1001ULL, 0, 1, pollStart + 1000);
    CHECK(v1.accepted && !v1.changed_vote && v1.option_index == 0);
    CHECK(poll.TotalVotes() == 1 && poll.Counts()[0] == 1);

    auto v1Change = poll.CastVote(1001ULL, 0, 2, pollStart + 2000);
    CHECK(v1Change.accepted && v1Change.changed_vote && v1Change.option_index == 1);
    CHECK(poll.TotalVotes() == 1 && poll.Counts()[0] == 0 && poll.Counts()[1] == 1);

    // Idempotent repeat vote for same option
    auto v1Same = poll.CastVote(1001ULL, 0, 2, pollStart + 2500);
    CHECK(v1Same.accepted && !v1Same.changed_vote && poll.TotalVotes() == 1 && poll.Counts()[1] == 1);

    // Additional votes: 2 for Inferno (3 total), 1 for Mirage, 1 via slot fallback (steamId=0) for Nuke -> 3/5 = 60%
    CHECK(poll.CastVote(1002ULL, 1, 2, pollStart + 3000).accepted);
    CHECK(poll.CastVote(1003ULL, 2, 1, pollStart + 3000).accepted);
    CHECK(poll.CastVote(0ULL, 4, 3, pollStart + 3000).accepted);
    // Change slot 4 vote from Nuke to Mirage -> Mirage=2, Inferno=2 (tie at 50% if 4 votes)
    CHECK(poll.CastVote(0ULL, 4, 1, pollStart + 3500).changed_vote);
    CHECK(poll.TotalVotes() == 4 && poll.Counts()[0] == 2 && poll.Counts()[1] == 2 && poll.Counts()[2] == 0);

    // Add 1 more vote for Inferno -> Inferno=3/5 = 60.0% >= 60.0%
    CHECK(poll.CastVote(1004ULL, 5, 2, pollStart + 4000).accepted);
    const ActivePollSnapshot pollSnap = poll.Snapshot(pollStart + 4000);
    CHECK(pollSnap.active && pollSnap.total_votes == 5 && pollSnap.remaining_seconds == 176);

    PollResult winRes = poll.Finish(true);
    CHECK(!poll.IsActive());
    CHECK(winRes.had_winner && !winRes.is_tie);
    CHECK(winRes.winner_index == 1 && winRes.winner_label == "Inferno");
    CHECK(winRes.winner_command == "map de_inferno");
    CHECK(winRes.total_votes == 5);
    CHECK(std::fabs(winRes.winner_percent - 60.0f) < 0.01f);

    // Below min_win_percent: unique leader with 50% < 60% clears winner_command
    req.min_win_percent = 60.0f;
    poll.Start(req, pollStart);
    CHECK(poll.CastVote(2001ULL, 0, 1, pollStart + 100).accepted);
    CHECK(poll.CastVote(2002ULL, 1, 1, pollStart + 100).accepted);
    CHECK(poll.CastVote(2003ULL, 2, 2, pollStart + 100).accepted);
    CHECK(poll.CastVote(2004ULL, 3, 3, pollStart + 100).accepted);
    PollResult lowPctRes = poll.Finish(false);
    CHECK(!lowPctRes.had_winner && !lowPctRes.is_tie);
    CHECK(lowPctRes.winner_index == 0 && lowPctRes.winner_label == "Mirage");
    CHECK(lowPctRes.winner_command.empty());

    // Tie on max votes: is_tie=true, had_winner=false, winner_command empty
    req.min_win_percent = 0.0f;
    poll.Start(req, pollStart);
    CHECK(poll.CastVote(3001ULL, 0, 1, pollStart + 100).accepted);
    CHECK(poll.CastVote(3002ULL, 1, 2, pollStart + 100).accepted);
    PollResult tieRes = poll.Finish();
    CHECK(tieRes.is_tie && !tieRes.had_winner && tieRes.winner_index == -1 && tieRes.winner_command.empty());

    // Feedback pulse request helper
    FeedbackConfig fbCfg;
    fbCfg.duration_seconds = 25;
    poll.Start(PollState::MakeFeedbackRequest(fbCfg), pollStart);
    CHECK(poll.IsFeedback() && poll.OptionCount() == 4 && poll.Question() == fbCfg.question);
    PollResult fbRes = poll.Finish();
    CHECK(fbRes.is_feedback && fbRes.option_labels.size() == 4);

    // 3. CountdownState: clamping, M:SS formatting, 5 Hz pct_step in 5% increments, Danger<=5s, finish
    CountdownState cd;
    CHECK(!cd.IsActive());
    CHECK(!cd.Step(1000).active);

    cd.Start(900, "  Event  ", "  Join now  ", "Admin", Tone::Info, 1000);
    CHECK(cd.IsActive() && cd.TotalSeconds() == 600);
    CHECK(cd.Title() == "Event" && cd.Subtitle() == "Join now");
    auto snapLong = cd.Snapshot(1000);
    CHECK(snapLong.active && snapLong.total_seconds == 600 && snapLong.remaining_seconds == 600);
    CHECK(CountdownState::FormatRemainingTime(65) == "1:05");
    CHECK(CountdownState::FormatRemainingTime(60) == "1:00");
    CHECK(CountdownState::FormatRemainingTime(9) == "9s");
    cd.Stop();
    CHECK(!cd.IsActive());

    const int64_t cdStart = 20'000;
    cd.Start(10, "Warmup End", "Get ready", "Admin", Tone::Warn, cdStart);
    CHECK(cd.IsActive() && cd.TotalSeconds() == 10);

    // Step at 5 Hz (every 200ms) from 20'000 to 30'000
    bool saw5PctStep = false;
    bool sawDangerTransition = false;
    int prevPct = 100;
    for (int64_t t = cdStart + 200; t < cdStart + 10'000; t += 200)
    {
        CountdownTick tick = cd.Step(t);
        CHECK(tick.active && !tick.finished);
        CHECK(tick.pct_step >= 0 && tick.pct_step <= 100);
        CHECK((tick.pct_step % 5) == 0);
        CHECK(tick.pct_step <= prevPct);
        if (tick.step_changed && prevPct - tick.pct_step == 5)
            saw5PctStep = true;
        if (tick.remaining_sec > 5)
            CHECK(tick.tone == Tone::Warn);
        else
        {
            CHECK(tick.tone == Tone::Danger);
            sawDangerTransition = true;
        }
        prevPct = tick.pct_step;
    }
    CHECK(saw5PctStep && sawDangerTransition);

    CountdownTick endTick = cd.Step(cdStart + 10'000);
    CHECK(!endTick.active && endTick.finished && endTick.remaining_sec == 0 && endTick.pct_step == 0);
    CHECK(!cd.IsActive());
}

void TestPersistentStoreAtomicRoundTrip()
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path tempDir = fs::temp_directory_path(ec) / "s2m_advertsystem_store_test";
    CHECK(!ec);
    fs::remove_all(tempDir, ec);

    struct TempDirGuard
    {
        fs::path path;
        ~TempDirGuard()
        {
            std::error_code cleanupEc;
            fs::remove_all(path, cleanupEc);
        }
    } guard{tempDir};

    PersistentStore store;
    store.Initialize(tempDir.string());
    CHECK(store.Load());
    CHECK(store.LastError().empty());
    CHECK(fs::exists(tempDir));

    const uint64_t sid = 76561198012345678ULL;
    CHECK(store.FindPlayer(sid) == nullptr);
    CHECK(store.IsHudEnabled(sid) == true);
    CHECK(store.IsSoundsMuted(sid) == false);
    CHECK(store.IsCategoryMuted(sid, Category::Ad) == false);

    // Mutate player preferences & session/dismissal state
    store.SetHudEnabled(sid, false);
    CHECK(store.ToggleCategoryMute(sid, Category::Ad) == true);
    store.SetSoundsMuted(sid, true);
    store.SetLanguageOverride(sid, "en");
    store.MarkSessionStart(sid, 1799900000LL);
    store.AddPlaytimeMinutes(sid, 12.5, 1799900100LL);
    store.AddPlaytimeMinutes(sid, 0.5, 1799900130LL);
    store.SetLastSeenChangelogVersion(sid, "1.0.0");
    store.SnoozeItem(sid, "discord_community", 24, 1799900000LL);
    store.DismissForever(sid, "vip_cta");
    store.IncrementLifetimeShow(sid, "discord_community");

    // Mutate analytics
    store.RecordImpression("discord_community", 1799900200LL);
    store.RecordDeferred("discord_community");
    store.RecordClick("discord_community");
    store.RecordDismiss("discord_community");
    store.RecordOptOutAfter("discord_community");
    store.RecordAudioAnnouncement();

    PollHistoryEntry pollRec;
    pollRec.timestamp_epoch = 1799900250LL;
    pollRec.question = "Next map?";
    pollRec.options = {"Mirage", "Inferno"};
    pollRec.counts = {7, 3};
    pollRec.total_votes = 10;
    pollRec.winner_index = 0;
    pollRec.winner_label = "Mirage";
    pollRec.is_feedback = false;
    store.RecordPollHistory(pollRec);

    FeedbackHistoryEntry fbRec;
    fbRec.timestamp_epoch = 1799900300LL;
    fbRec.map_name = "de_mirage";
    fbRec.question = "Server pulse?";
    fbRec.options = {"Great", "Good"};
    fbRec.counts = {9, 2};
    fbRec.total_votes = 11;
    store.RecordFeedbackHistory(fbRec);

    CHECK(store.IsPlayersDirty());
    CHECK(store.IsAnalyticsDirty());

    LiveStateSnapshot snap;
    snap.updated_epoch = 1799900400LL;
    snap.customhud_connected = true;
    snap.quiet_mode = false;
    snap.current_map = "de_mirage";
    snap.round_phase = MatchPhase::LiveRound;
    snap.online_players = 16;
    snap.deferred_queue_size = 2;

    CHECK(store.FlushIfDirty(&snap, true));
    CHECK(store.LastError().empty());
    CHECK(!store.IsPlayersDirty());
    CHECK(!store.IsAnalyticsDirty());
    CHECK(fs::exists(store.PlayersPath()));
    CHECK(fs::exists(store.AnalyticsPath()));
    CHECK(fs::exists(store.StatePath()));

    // Verify zero leftover .tmp files
    for (const auto& entry : fs::directory_iterator(tempDir))
    {
        CHECK(entry.path().extension() != ".tmp");
    }

    // Verify state.json parses cleanly
    {
        std::ifstream ifs(store.StatePath(), std::ios::binary);
        CHECK(ifs.is_open());
        std::string stateRaw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        std::string parseErr;
        JsonValue stateDoc = MiniJson::Parse(stateRaw, &parseErr);
        CHECK(parseErr.empty() && stateDoc.IsObject());
        CHECK(stateDoc.GetString("current_map") == "de_mirage");
        CHECK(stateDoc.GetInt("online_players") == 16);
    }

    // Reload into a fresh PersistentStore and verify all fields persist
    PersistentStore reloaded;
    reloaded.Initialize(tempDir.string());
    CHECK(reloaded.Load());
    CHECK(reloaded.LastError().empty());
    CHECK(!reloaded.IsPlayersDirty());
    CHECK(!reloaded.IsAnalyticsDirty());

    CHECK(reloaded.IsHudEnabled(sid) == false);
    CHECK(reloaded.IsCategoryMuted(sid, Category::Ad) == true);
    CHECK(reloaded.IsSoundsMuted(sid) == true);
    const PlayerPersistentProfile* profile = reloaded.FindPlayer(sid);
    CHECK(profile != nullptr);
    CHECK(profile->language_override == "en");
    CHECK(profile->session_count == 1);
    CHECK(profile->total_playtime_minutes == 13);
    CHECK(profile->last_seen_changelog_version == "1.0.0");
    CHECK(profile->lifetime_shows.at("discord_community") == 1);

    bool isSnoozed = false;
    CHECK(reloaded.IsDismissedOrSnoozed(sid, "vip_cta", 1799900500LL, isSnoozed) && !isSnoozed);
    CHECK(reloaded.IsDismissedOrSnoozed(sid, "discord_community", 1799900500LL, isSnoozed) && isSnoozed);
    CHECK(!reloaded.IsDismissedOrSnoozed(sid, "discord_community", 1799900000LL + 24 * 3600LL, isSnoozed) && !isSnoozed);

    const AnalyticsData& analytics = reloaded.Analytics();
    CHECK(analytics.total_deliveries == 1);
    CHECK(analytics.total_audio == 1);
    CHECK(analytics.total_polls == 1);
    CHECK(analytics.items.at("discord_community").impressions == 1);
    CHECK(analytics.items.at("discord_community").deferred == 1);
    CHECK(analytics.items.at("discord_community").clicks == 1);
    CHECK(analytics.items.at("discord_community").dismisses == 1);
    CHECK(analytics.items.at("discord_community").opt_outs_after == 1);
    CHECK(analytics.poll_history.size() == 1 && analytics.poll_history[0].winner_label == "Mirage");
    CHECK(analytics.feedback_history.size() == 1 && analytics.feedback_history[0].map_name == "de_mirage");

    // Second flush with no dirty state still succeeds and updates state.json cleanly when forced
    snap.online_players = 18;
    CHECK(reloaded.FlushIfDirty(&snap, true));
    for (const auto& entry : fs::directory_iterator(tempDir))
    {
        CHECK(entry.path().extension() != ".tmp");
    }

    // Corrupted JSON file logs LastError without crashing
    {
        std::ofstream bad(reloaded.PlayersPath(), std::ios::binary | std::ios::trunc);
        bad << "{broken";
    }
    PersistentStore corrupted;
    corrupted.Initialize(tempDir.string());
    CHECK(!corrupted.Load());
    CHECK(!corrupted.LastError().empty());
}

void TestSlotArbitratorPreemptionAndOptOut()
{
    SlotArbitrator arb;

    // Bounds safety
    SlotHudPayload brand;
    brand.kind = HudSlotKind::Card;
    brand.tag = "SERVER";
    brand.title = "Turkiye Arena";
    brand.subtitle = "de_mirage | 14/24";
    brand.tone = Tone::Accent;
    CHECK(!arb.SetPersistent(-1, HudSlotKind::Card, brand));
    CHECK(!arb.SetPersistent(64, HudSlotKind::Card, brand));
    CHECK(!arb.ClearPersistent(-1, HudSlotKind::Card));

    // [RF-3] Persistent BrandCorner on HudSlotKind::Card renders immediately when unblocked
    CHECK(arb.SetPersistent(3, HudSlotKind::Card, brand));
    CHECK(arb.HasPersistent(3, HudSlotKind::Card));
    CHECK(!arb.HasActiveTransient(3, HudSlotKind::Card));
    CHECK(arb.ActivePayload(3, HudSlotKind::Card)->title == "Turkiye Arena");

    // Overlapping transient Pills "p1" (1000ms) and "p2" (2000ms)
    SlotHudPayload pill1;
    pill1.kind = HudSlotKind::Card;
    pill1.tag = "PILL";
    pill1.title = "Pill 1";
    pill1.subtitle = "First transient";
    pill1.tone = Tone::Info;
    arb.PushTransient(3, HudSlotKind::Card, "p1", pill1, 1000);
    CHECK(arb.HasActiveTransient(3, HudSlotKind::Card));
    CHECK(arb.ActivePayload(3, HudSlotKind::Card)->title == "Pill 1");

    SlotHudPayload pill2;
    pill2.kind = HudSlotKind::Card;
    pill2.tag = "PILL";
    pill2.title = "Pill 2";
    pill2.subtitle = "Second transient";
    pill2.tone = Tone::Gold;
    arb.PushTransient(3, HudSlotKind::Card, "p2", pill2, 2000);
    CHECK(arb.ActivePayload(3, HudSlotKind::Card)->title == "Pill 2");

    // Updating persistent BrandCorner while "p2" holds the slot must NOT preempt "p2"
    SlotHudPayload updatedBrand = brand;
    updatedBrand.subtitle = "de_mirage | 16/24";
    CHECK(!arb.SetPersistent(3, HudSlotKind::Card, updatedBrand));
    CHECK(arb.ActivePayload(3, HudSlotKind::Card)->title == "Pill 2");

    // At 1100ms, "p1" expired underneath, but "p2" still holds the slot -> no restore yet
    std::vector<std::pair<int, SlotHudPayload>> restores;
    std::vector<std::pair<int, HudSlotKind>> clears;
    arb.TickExpirations(1100, restores, clears);
    CHECK(restores.empty());
    CHECK(clears.empty());
    CHECK(arb.HasActiveTransient(3, HudSlotKind::Card));
    CHECK(arb.ActivePayload(3, HudSlotKind::Card)->title == "Pill 2");

    // At 2100ms, "p2" expires -> outRestores emits updated BrandCorner
    arb.TickExpirations(2100, restores, clears);
    CHECK(clears.empty());
    CHECK(restores.size() == 1);
    CHECK(restores[0].first == 3);
    CHECK(restores[0].second.kind == HudSlotKind::Card);
    CHECK(restores[0].second.title == "Turkiye Arena");
    CHECK(restores[0].second.subtitle == "de_mirage | 16/24");
    CHECK(!arb.HasActiveTransient(3, HudSlotKind::Card));

    // Uncovering an earlier longer-lived transient before falling back to persistent
    SlotHudPayload earlyLong = pill1;
    earlyLong.title = "Longer Pill";
    arb.PushTransient(3, HudSlotKind::Card, "long", earlyLong, 3500);
    SlotHudPayload lateShort = pill2;
    lateShort.title = "Shorter Pill";
    arb.PushTransient(3, HudSlotKind::Card, "short", lateShort, 3000);
    arb.TickExpirations(3100, restores, clears);
    CHECK(clears.empty());
    CHECK(restores.size() == 1);
    CHECK(restores[0].second.title == "Longer Pill");
    arb.TickExpirations(3600, restores, clears);
    CHECK(clears.empty());
    CHECK(restores.size() == 1);
    CHECK(restores[0].second.title == "Turkiye Arena");

    // Same ownerKey replacement refreshes expiration without leaving duplicate stack entry
    arb.PushTransient(3, HudSlotKind::Card, "dup", pill1, 4000);
    arb.PushTransient(3, HudSlotKind::Card, "dup", pill2, 5000);
    arb.TickExpirations(4100, restores, clears);
    CHECK(restores.empty() && clears.empty());
    arb.TickExpirations(5100, restores, clears);
    CHECK(restores.size() == 1 && restores[0].second.title == "Turkiye Arena");

    // Stats slot without persistent Metric emits outClears on PopTransient
    SlotHudPayload summary;
    summary.kind = HudSlotKind::Stats;
    summary.title = "Round Summary";
    summary.rows.push_back(SlotHudRow{"Winner", "", "Mirage", Tone::Ok, -1.0f, false});
    arb.PushTransient(3, HudSlotKind::Stats, "summary", summary, 0);
    std::optional<SlotHudPayload> popRestore;
    bool popClear = false;
    CHECK(arb.PopTransient(3, HudSlotKind::Stats, "summary", popRestore, popClear));
    CHECK(!popRestore.has_value() && popClear);

    // Tracker slot with persistent KeyHints restores KeyHints when PollTracker pops
    SlotHudPayload keyHints;
    keyHints.kind = HudSlotKind::Tracker;
    keyHints.title = "KISAYOLLAR";
    keyHints.rows.push_back(SlotHudRow{"!bildirimler", "", "Ayarlar", Tone::Info, -1.0f, false});
    CHECK(arb.SetPersistent(3, HudSlotKind::Tracker, keyHints));

    SlotHudPayload pollTracker;
    pollTracker.kind = HudSlotKind::Tracker;
    pollTracker.title = "Next Map?";
    pollTracker.tag = "18s";
    pollTracker.rows.push_back(SlotHudRow{"1. Mirage", "", "3", Tone::Accent, 0.75f, false});
    arb.PushTransient(3, HudSlotKind::Tracker, "poll_tracker", pollTracker, 0);
    CHECK(arb.ActivePayload(3, HudSlotKind::Tracker)->title == "Next Map?");
    CHECK(arb.PopTransient(3, HudSlotKind::Tracker, "poll_tracker", popRestore, popClear));
    CHECK(popRestore.has_value() && !popClear);
    CHECK(popRestore->title == "KISAYOLLAR");

    // [RF-3] OnPlayerOptOutOrDisconnect clears BOTH persistent and transient state so restores never fire
    CHECK(arb.SetPersistent(7, HudSlotKind::Card, brand));
    CHECK(arb.SetPersistent(7, HudSlotKind::Stats, summary));
    CHECK(arb.SetPersistent(7, HudSlotKind::Tracker, keyHints));
    arb.PushTransient(7, HudSlotKind::Card, "p_dc", pill1, 9000);
    arb.PushTransient(7, HudSlotKind::Stats, "s_dc", summary, 9000);
    arb.PushTransient(7, HudSlotKind::Tracker, "t_dc", pollTracker, 9000);

    arb.OnPlayerOptOutOrDisconnect(7);
    CHECK(!arb.HasPersistent(7, HudSlotKind::Card) && !arb.HasActiveTransient(7, HudSlotKind::Card));
    CHECK(!arb.HasPersistent(7, HudSlotKind::Stats) && !arb.HasActiveTransient(7, HudSlotKind::Stats));
    CHECK(!arb.HasPersistent(7, HudSlotKind::Tracker) && !arb.HasActiveTransient(7, HudSlotKind::Tracker));
    CHECK(!arb.ActivePayload(7, HudSlotKind::Card).has_value());

    arb.TickExpirations(10000, restores, clears);
    CHECK(restores.empty());
    CHECK(clears.empty());
}

void TestOpenMenuGuardDefersAutoPrompt()
{
    // [RF-4] Auto-triggered menus defer when any menu is already open; manual commands open immediately
    CHECK(ShouldDeferAutoMenu(true, true) == true);
    CHECK(ShouldDeferAutoMenu(true, false) == false);
    CHECK(ShouldDeferAutoMenu(false, true) == false);
    CHECK(ShouldDeferAutoMenu(false, false) == false);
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
    run("MapWildcardNegationAndMidnightWindow", TestMapWildcardNegationAndMidnightWindow);
    run("RuleEngineVisibilityBudgetAndDryRun", TestRuleEngineVisibilityBudgetAndDryRun);
    run("InteractivePollAndCountdown", TestInteractivePollAndCountdown);
    run("PersistentStoreAtomicRoundTrip", TestPersistentStoreAtomicRoundTrip);
    run("SlotArbitratorPreemptionAndOptOut", TestSlotArbitratorPreemptionAndOptOut);
    run("OpenMenuGuardDefersAutoPrompt", TestOpenMenuGuardDefersAutoPrompt);

    std::printf("\nSummary: %d passed, %d failed\n", g_passed, g_failed);
    if (g_failed == 0)
        std::printf("ALL TESTS PASSED\n");
    return g_failed == 0 ? 0 : 1;
}
