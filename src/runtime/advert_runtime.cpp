#include "runtime/advert_runtime.h"

#include "core/json_codec.h"
#include "runtime/external_service.h"
#include "runtime/sound_service.h"
#include "ui/hud_bridge.h"

#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModClients.h>
#include <source2mod/ISource2ModConVars.h>
#include <source2mod/ISource2ModEntities.h>
#include <source2mod/ISource2ModEvents.h>
#include <source2mod/ISource2ModHooks.h>
#include <source2mod/ISource2ModMaps.h>
#include <source2mod/ISource2ModPaths.h>
#include <source2mod/ISource2ModPermissions.h>
#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/ISource2ModScheduler.h>
#include <source2mod/ISource2ModTranslations.h>
#include <source2mod/sdk/schema/classes/CCSGameRules.h>
#include <source2mod/sdk/schema/classes/CCSPlayerController.h>

#include <igameevents.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

SOURCE2MOD_GLOBALVARS();

namespace fs = std::filesystem;

namespace s2m_advertsystem
{

namespace
{

int64_t NowMonotonicMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

int64_t NowUtcEpoch()
{
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

void GetLocalCalendar(int64_t epochSec, int& outWeekday, int& outMinutesOfDay, std::tm& outLocalTm)
{
    std::time_t tt = static_cast<std::time_t>(epochSec);
    std::tm localTm{};
#if defined(_WIN32)
    localtime_s(&localTm, &tt);
#else
    localtime_r(&tt, &localTm);
#endif
    outLocalTm = localTm;
    outWeekday = localTm.tm_wday;
    outMinutesOfDay = localTm.tm_hour * 60 + localTm.tm_min;
}

std::string FormatTm(const std::tm& tmVal, const char* fmt)
{
    char buf[64]{};
    if (std::strftime(buf, sizeof(buf), fmt, &tmVal) == 0)
        return {};
    return std::string(buf);
}

std::string FormatDurationShort(int64_t totalSec)
{
    if (totalSec <= 0) return "0s";
    int64_t days = totalSec / 86400;
    int64_t hours = (totalSec % 86400) / 3600;
    int64_t mins = (totalSec % 3600) / 60;
    int64_t secs = totalSec % 60;
    char buf[64]{};
    if (days > 0)
        std::snprintf(buf, sizeof(buf), "%lldd %lldh", static_cast<long long>(days), static_cast<long long>(hours));
    else if (hours > 0)
        std::snprintf(buf, sizeof(buf), "%lldh %lldm", static_cast<long long>(hours), static_cast<long long>(mins));
    else if (mins > 0)
        std::snprintf(buf, sizeof(buf), "%lldm %llds", static_cast<long long>(mins), static_cast<long long>(secs));
    else
        std::snprintf(buf, sizeof(buf), "%llds", static_cast<long long>(secs));
    return std::string(buf);
}

std::string ToLowerAscii(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s)
    {
        if (c >= 'A' && c <= 'Z') out.push_back(static_cast<char>(c - 'A' + 'a'));
        else out.push_back(static_cast<char>(c));
    }
    return out;
}

std::string NormalizeLangCode(std::string_view raw)
{
    const std::string lower = ToLowerAscii(raw);
    if (lower.rfind("tr", 0) == 0 || lower.find("turk") != std::string::npos) return "tr";
    if (lower.rfind("en", 0) == 0 || lower.find("eng") != std::string::npos) return "en";
    if (lower.size() >= 2) return lower.substr(0, 2);
    return {};
}

bool ReadFileToString(const fs::path& p, std::string& out)
{
    std::error_code ec;
    if (!fs::exists(p, ec) || !fs::is_regular_file(p, ec)) return false;
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    out = ss.str();
    return true;
}

bool WriteStringAtomic(const fs::path& p, const std::string& data)
{
    std::error_code ec;
    if (p.has_parent_path())
        fs::create_directories(p.parent_path(), ec);
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
        ofs.flush();
        if (!ofs.good()) return false;
    }
    fs::rename(tmp, p, ec);
    if (ec)
    {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

std::string ResolveDefaultConfigDir()
{
    if (g_pSource2ModPaths && PLUGIN_CONFIG_DIR())
        return PLUGIN_CONFIG_DIR();
    if (g_pSource2ModPaths && SOURCE2MOD_CONFIGS_DIR())
        return (fs::path(SOURCE2MOD_CONFIGS_DIR()) / "s2m_advertsystem").string();
    return "addons/source2mod/configs/s2m_advertsystem";
}

} // namespace

AdvertRuntime::AdvertRuntime()
    : m_rng(static_cast<std::mt19937::result_type>(NowUtcEpoch() ^ 0x9E3779B9ULL))
{
}

AdvertRuntime::~AdvertRuntime()
{
    Unload();
}

bool AdvertRuntime::Initialize(
    HudBridge* hud,
    SoundService* sound,
    ExternalService* external,
    const std::string& configPath,
    const std::string& dataDir)
{
    m_hud = hud;
    m_sound = sound;
    m_external = external;

    const std::string baseDir = ResolveDefaultConfigDir();
    m_configPath = configPath.empty() ? (fs::path(baseDir) / "config.json").string() : configPath;
    m_dataDir = dataDir.empty() ? (fs::path(baseDir) / "data").string() : dataDir;

    m_config = CreateDefaultConfig();
    std::string raw;
    if (ReadFileToString(m_configPath, raw))
    {
        AdvertConfig parsed;
        std::vector<std::string> warnings;
        if (JsonCodec::DecodeConfig(raw, parsed, warnings))
        {
            m_config = std::move(parsed);
            for (const auto& w : warnings)
                SOURCE2MOD_LOG("Config warning: %s\n", w.c_str());
        }
        else
        {
            SOURCE2MOD_LOG("Failed to parse %s; using defaults.\n", m_configPath.c_str());
        }
    }
    else
    {
        WriteStringAtomic(m_configPath, JsonCodec::EncodeConfig(m_config, true));
    }

    m_quietMode = m_config.general.quiet_mode;
    m_store.Initialize(m_dataDir);
    m_store.Load();

    if (m_hud) m_hud->Initialize(&m_config, &m_store);
    if (m_sound) m_sound->Initialize(&m_config, &m_store);
    if (m_external) m_external->Initialize(&m_config);

    m_initialized = true;
    return true;
}

bool AdvertRuntime::Load(bool late)
{
    if (!m_initialized) return false;
    if (m_loaded) return true;

    m_loaded = true;
    m_mapStartTimeMs = NowMonotonicMs();
    m_firstBroadcastTimeMs = m_mapStartTimeMs + static_cast<int64_t>(std::max(0, m_config.broadcasts.initial_delay_seconds)) * 1000LL;

    if (g_pSource2ModMaps)
    {
        if (const char* m = g_pSource2ModMaps->GetCurrentMap(); m && m[0] != '\0')
            m_currentMap = m;
    }

    HookGameEvents();

    if (g_pSource2ModHooks && m_gameFrameHook == 0)
    {
        m_gameFrameHook = g_pSource2ModHooks->Hook(
            HookPoint::GameFrame,
            HookTarget::All(),
            [this](GameFrameContext&, bool) -> Action {
                if (m_hud) m_hud->OnTick();
                return Action::Ignore;
            },
            true);
    }

    StartRepeatingTimers();

    if (late)
    {
        SyncAllSlotsFromEngine();
        RefreshAllAmbientWidgets();
    }

    return true;
}

void AdvertRuntime::Unload()
{
    if (!m_loaded) return;
    m_loaded = false;

    StopAllTimers();
    UnhookGameEvents();

    if (g_pSource2ModHooks && m_gameFrameHook != 0)
    {
        g_pSource2ModHooks->Unhook(m_gameFrameHook);
        m_gameFrameHook = 0;
    }

    if (m_poll.IsActive())
        FinishActivePoll(false);
    if (m_countdown.IsActive())
        m_countdown.Stop();

    const int64_t nowEpoch = NowUtcEpoch();
    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
    {
        if (auto* st = m_slots.GetActive(slot))
        {
            if (st->steam_id64 != 0 && st->connected_at_epoch > 0 && nowEpoch > st->connected_at_epoch)
            {
                const double mins = static_cast<double>(nowEpoch - st->connected_at_epoch) / 60.0;
                if (mins > 0.1) m_store.AddPlaytimeMinutes(st->steam_id64, mins, nowEpoch);
            }
            if (m_hud) m_hud->HideAllHud(slot);
        }
    }

    const LiveStateSnapshot snap = BuildStateSnapshot();
    m_store.FlushIfDirty(&snap, true);
    m_slots.ResetAll();
}

bool AdvertRuntime::ReloadConfig(std::string* outError, std::vector<std::string>* outWarnings)
{
    std::string raw;
    if (!ReadFileToString(m_configPath, raw))
    {
        if (outError) *outError = "config.json not found at " + m_configPath;
        return false;
    }

    AdvertConfig parsed;
    std::vector<std::string> warnings;
    if (!JsonCodec::DecodeConfig(raw, parsed, warnings))
    {
        if (outError) *outError = "invalid config.json";
        return false;
    }

    m_config = std::move(parsed);
    m_quietMode = m_config.general.quiet_mode;
    if (outWarnings) *outWarnings = std::move(warnings);

    if (m_loaded)
    {
        StopRepeatingTimers();
        StartRepeatingTimers();
        RefreshAllAmbientWidgets();
    }
    return true;
}

void AdvertRuntime::OnMapStart(const std::string& mapName)
{
    if (!mapName.empty())
        m_currentMap = mapName;
    else if (g_pSource2ModMaps)
    {
        if (const char* m = g_pSource2ModMaps->GetCurrentMap(); m && m[0] != '\0')
            m_currentMap = m;
    }

    m_mapStartTimeMs = NowMonotonicMs();
    m_firstBroadcastTimeMs = m_mapStartTimeMs + static_cast<int64_t>(std::max(0, m_config.broadcasts.initial_delay_seconds)) * 1000LL;
    m_phase = MatchPhase::LiveRound;
    m_currentRound = 0;
    m_autoFeedbackTriggered = false;
    m_mapEndNoticeSent = false;
    m_changelogNotified.fill(false);

    if (m_loaded)
        RefreshAllAmbientWidgets();
}

void AdvertRuntime::OnMapEnd()
{
    if (m_poll.IsActive())
        FinishActivePoll(false);
    if (m_countdown.IsActive())
        StopCountdown(false);

    if (m_hud)
    {
        for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
            m_hud->HideAllHud(slot);
    }

    const int64_t nowEpoch = NowUtcEpoch();
    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
    {
        if (auto* st = m_slots.GetActive(slot))
        {
            if (st->steam_id64 != 0 && st->connected_at_epoch > 0 && nowEpoch > st->connected_at_epoch)
            {
                const double mins = static_cast<double>(nowEpoch - st->connected_at_epoch) / 60.0;
                if (mins > 0.1) m_store.AddPlaytimeMinutes(st->steam_id64, mins, nowEpoch);
            }
            st->Reset(slot);
        }
    }

    const LiveStateSnapshot snap = BuildStateSnapshot();
    m_store.FlushIfDirty(&snap, true);
}

void AdvertRuntime::OnClientPutInServer(int slot, bool lateSync)
{
    if (slot < 0 || slot >= SlotStateTable::kMaxSlots) return;
    CCSPlayerController* ctrl = CBasePlayerController::FromSlot(slot);
    if (!ctrl || !ctrl->IsConnected()) return;
    if (m_config.general.skip_bots && ctrl->IsBot()) return;

    PlayerSlotState* st = m_slots.Get(slot);
    if (!st) return;

    const int64_t nowEpoch = NowUtcEpoch();
    st->Reset(slot);
    st->active = true;
    st->slot = slot;
    st->steam_id64 = ResolveSteamId(slot, ctrl);
    st->user_id = ctrl->GetUserID();
    if (const char* nm = ctrl->GetPlayerName(); nm && nm[0] != '\0')
        st->name = nm;
    else
        st->name = "Player";
    st->team = static_cast<int>(ctrl->m_iTeamNum());
    st->ping = static_cast<int>(ctrl->m_iPing());
    st->is_alive = ctrl->GetHealth() > 0;
    st->connected_at_epoch = nowEpoch;
    st->welcome_due_epoch = nowEpoch + std::clamp(m_config.welcome.delay_seconds, 1, 30);
    st->welcomed = lateSync;
    st->public_join_announced = lateSync;
    m_changelogNotified[static_cast<size_t>(slot)] = lateSync;

    if (g_pSource2ModClients)
    {
        const std::string clLang = g_pSource2ModClients->GetClientConVar(CPlayerSlot(slot), "cl_language");
        const std::string norm = NormalizeLangCode(clLang);
        st->language = norm.empty() ? m_config.general.default_language : norm;
    }
    else
    {
        st->language = m_config.general.default_language;
    }

    if (st->steam_id64 != 0)
        m_store.MarkSessionStart(st->steam_id64, nowEpoch);

    if (!lateSync && m_config.welcome.public_join_enabled && !m_quietMode)
    {
        const int floodSec = std::max(0, m_config.budget.join_flood_guard_seconds);
        bool floodBlocked = false;
        if (st->steam_id64 != 0 && floodSec > 0)
        {
            auto it = m_lastJoinNoticeEpoch.find(st->steam_id64);
            if (it != m_lastJoinNoticeEpoch.end() && (nowEpoch - it->second) < floodSec)
                floodBlocked = true;
            else
                m_lastJoinNoticeEpoch[st->steam_id64] = nowEpoch;
        }
        if (!floodBlocked)
        {
            st->public_join_announced = true;
            const auto* prof = st->steam_id64 != 0 ? m_store.FindPlayer(st->steam_id64) : nullptr;
            EmitPublicJoinOrLeaveNotice(slot, m_config.welcome.public_join_mode, m_config.welcome.public_join_message,
                                        *st, prof, IsPlayerVip(slot, st->steam_id64), Tone::Ok);
        }
    }
}

void AdvertRuntime::OnClientAuthorized(int slot, uint64_t steamId)
{
    if (steamId == 0) return;
    if (auto* st = m_slots.GetActive(slot))
    {
        if (st->steam_id64 == 0)
        {
            st->steam_id64 = steamId;
            m_store.MarkSessionStart(steamId, NowUtcEpoch());
        }
    }
}

void AdvertRuntime::OnClientDisconnect(int slot)
{
    if (slot < 0 || slot >= SlotStateTable::kMaxSlots) return;
    if (m_hud) m_hud->OnClientDisconnected(slot);

    PlayerSlotState* st = m_slots.GetActive(slot);
    if (!st) return;

    const int64_t nowEpoch = NowUtcEpoch();
    if (st->steam_id64 != 0 && st->connected_at_epoch > 0 && nowEpoch > st->connected_at_epoch)
    {
        const double mins = static_cast<double>(nowEpoch - st->connected_at_epoch) / 60.0;
        if (mins > 0.1)
            m_store.AddPlaytimeMinutes(st->steam_id64, mins, nowEpoch);
    }

    const PlayerSlotState snapshot = *st;
    const auto* prof = snapshot.steam_id64 != 0 ? m_store.FindPlayer(snapshot.steam_id64) : nullptr;
    const bool wasVip = IsPlayerVip(slot, snapshot.steam_id64);

    st->Reset(slot);
    m_changelogNotified[static_cast<size_t>(slot)] = false;
    m_lastDeliveredEntryId[static_cast<size_t>(slot)].clear();
    m_lastDeliveredEntryMs[static_cast<size_t>(slot)] = 0;

    if (snapshot.welcomed && m_config.welcome.public_leave_enabled && !m_quietMode)
    {
        const int floodSec = std::max(0, m_config.budget.join_flood_guard_seconds);
        bool floodBlocked = false;
        if (snapshot.steam_id64 != 0 && floodSec > 0)
        {
            auto it = m_lastLeaveNoticeEpoch.find(snapshot.steam_id64);
            if (it != m_lastLeaveNoticeEpoch.end() && (nowEpoch - it->second) < floodSec)
                floodBlocked = true;
            else
                m_lastLeaveNoticeEpoch[snapshot.steam_id64] = nowEpoch;
        }
        if (!floodBlocked)
        {
            EmitPublicJoinOrLeaveNotice(slot, m_config.welcome.public_leave_mode, m_config.welcome.public_leave_message,
                                        snapshot, prof, wasVip, Tone::Danger);
        }
    }
}

void AdvertRuntime::SetInteractiveUiCallbacks(InteractiveUiCallbacks callbacks) { m_uiCallbacks = std::move(callbacks); }
void AdvertRuntime::SetPromptUiCallback(InteractiveUiCallbacks::PromptUiFn cb) { m_uiCallbacks.open_prompt = std::move(cb); }
void AdvertRuntime::SetPollUiCallback(InteractiveUiCallbacks::PollUiFn cb) { m_uiCallbacks.open_poll = std::move(cb); }
void AdvertRuntime::SetMotdUiCallback(InteractiveUiCallbacks::MotdUiFn cb) { m_uiCallbacks.open_motd = std::move(cb); }
void AdvertRuntime::SetQuickGridUiCallback(InteractiveUiCallbacks::QuickGridUiFn cb) { m_uiCallbacks.open_quickgrid = std::move(cb); }

void AdvertRuntime::SetListenerCallbacks(RuntimeListenerCallbacks callbacks) { m_eventCallbacks = std::move(callbacks); }
void AdvertRuntime::SetOnPromptResponded(RuntimeListenerCallbacks::PromptRespondedFn cb) { m_eventCallbacks.on_prompt_responded = std::move(cb); }
void AdvertRuntime::SetOnPollCompleted(RuntimeListenerCallbacks::PollCompletedFn cb) { m_eventCallbacks.on_poll_completed = std::move(cb); }
void AdvertRuntime::SetOnFeedbackSubmitted(RuntimeListenerCallbacks::FeedbackSubmittedFn cb) { m_eventCallbacks.on_feedback_submitted = std::move(cb); }

bool AdvertRuntime::BroadcastNextScheduled(bool force)
{
    if (!m_config.general.enabled || (!force && !m_config.broadcasts.enabled))
        return false;
    if (m_config.broadcasts.entries.empty())
        return false;

    SyncAllSlotsFromEngine();
    const int64_t nowMs = NowMonotonicMs();
    const int64_t nowEpoch = NowUtcEpoch();
    if (!force && nowMs < m_firstBroadcastTimeMs)
        return false;

    const RuleContext ctx = BuildRuleContext(nowMs, nowEpoch);
    if (!force && m_config.broadcasts.skip_when_empty && ctx.human_players <= 0)
        return false;

    std::vector<size_t> candidates;
    for (size_t i = 0; i < m_config.broadcasts.entries.size(); ++i)
    {
        SkipReason reason = SkipReason::None;
        if (RuleEngine::CheckGlobalConditions(m_config.broadcasts.entries[i], ctx, reason))
            candidates.push_back(i);
    }
    if (candidates.empty())
        return false;

    size_t pickedIdx = candidates[0];
    if (ToLowerAscii(m_config.broadcasts.mode) == "weighted_random")
    {
        int totalWeight = 0;
        for (size_t idx : candidates)
            totalWeight += std::max(1, m_config.broadcasts.entries[idx].weight);
        std::uniform_int_distribution<int> dist(1, std::max(1, totalWeight));
        int roll = dist(m_rng);
        for (size_t idx : candidates)
        {
            roll -= std::max(1, m_config.broadcasts.entries[idx].weight);
            if (roll <= 0)
            {
                pickedIdx = idx;
                break;
            }
        }
        m_lastRandomEntryId = m_config.broadcasts.entries[pickedIdx].id;
    }
    else
    {
        const size_t total = m_config.broadcasts.entries.size();
        for (size_t step = 0; step < total; ++step)
        {
            const size_t probe = (m_rotationCursor + step) % total;
            SkipReason reason = SkipReason::None;
            if (RuleEngine::CheckGlobalConditions(m_config.broadcasts.entries[probe], ctx, reason))
            {
                pickedIdx = probe;
                m_rotationCursor = (probe + 1) % total;
                break;
            }
        }
    }

    const BroadcastEntry& entry = m_config.broadcasts.entries[pickedIdx];
    bool anyDelivered = false;
    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
    {
        if (!m_slots.GetActive(slot)) continue;
        if (SendEntryToPlayer(slot, entry, !force))
            anyDelivered = true;
    }

    if (anyDelivered)
        RecordRecentDelivery(entry.id, entry.channel, entry.tone, entry.title, entry.text);

    return anyDelivered;
}

bool AdvertRuntime::SendEntryToPlayer(int slot, const BroadcastEntry& entry, bool isAuto)
{
    PlayerSlotState* st = m_slots.GetActive(slot);
    if (!st) return false;
    SyncSlotFromController(slot);

    const int64_t nowMs = NowMonotonicMs();
    const int64_t nowEpoch = NowUtcEpoch();
    const RuleContext ctx = BuildRuleContext(nowMs, nowEpoch);
    const auto* prof = st->steam_id64 != 0 ? m_store.FindPlayer(st->steam_id64) : nullptr;
    const auto permCheck = BuildPermissionChecker();

    const RuleEvaluation eval = RuleEngine::EvaluateForPlayer(entry, ctx, m_config.budget, *st, prof, permCheck);
    if (!eval.deliver_now)
    {
        if (eval.should_defer)
        {
            DeferredDelivery def;
            def.key = entry.rule.coalesce_key.empty() ? entry.id : entry.rule.coalesce_key;
            def.entry_id = entry.id;
            def.visibility = entry.rule.visibility;
            def.channel = entry.channel;
            def.tone = entry.tone;
            def.category = entry.category;
            def.priority = entry.priority;
            def.title = entry.title;
            def.text = entry.text;
            def.action_command = entry.action_command;
            def.accept_label = entry.action_label;
            def.dismiss_behavior = entry.dismiss_behavior;
            def.snooze_hours = entry.snooze_hours;
            def.sound_event = entry.sound_event;
            def.duration_seconds = entry.duration_seconds;
            const int ttl = entry.rule.defer_ttl_seconds > 0 ? entry.rule.defer_ttl_seconds : m_config.budget.deferred_default_ttl_seconds;
            if (st->EnqueueDeferred(def.key, def.visibility, ttl, nowMs, m_config.budget.deferred_max_queue_per_player, std::move(def)))
                m_store.RecordDeferred(entry.id);
        }
        return false;
    }

    const ServerTextContext srvCtx = BuildServerContext();
    const std::string lang = ResolvePlayerLanguage(*st, prof);
    ResolvedDelivery item;
    item.entry_id = entry.id;
    item.channel = entry.channel;
    item.tone = entry.tone;
    item.category = entry.category;
    item.priority = entry.priority;
    item.title = ResolveLocalizedField(entry.title, entry.localized_title, lang);
    item.text = ResolveLocalizedField(entry.text, entry.localized_text, lang);
    item.chat_text = ResolveLocalizedField(entry.chat_text, entry.localized_chat_text, lang);
    item.badge = entry.badge;
    item.action_label = entry.action_label;
    item.action_command = entry.action_command;
    item.dismiss_behavior = entry.dismiss_behavior;
    item.snooze_hours = entry.snooze_hours;
    item.sound_event = entry.sound_event;
    item.duration_seconds = entry.duration_seconds;
    item.record_inbox = entry.record_inbox;

    return DeliverResolvedToSlot(slot, *st, prof, item, srvCtx, IsPlayerVip(slot, st->steam_id64),
                                 isAuto, entry.rule.cooldown_per_player_seconds, nowMs, nowEpoch);
}

bool AdvertRuntime::SendEntryToPlayer(int slot, const std::string& entryId, bool isAuto)
{
    for (const auto& entry : m_config.broadcasts.entries)
    {
        if (entry.id == entryId)
            return SendEntryToPlayer(slot, entry, isAuto);
    }
    return false;
}

bool AdvertRuntime::TriggerToast(
    const std::string& title,
    const std::string& text,
    Tone tone,
    float durationSec,
    TargetTeam team,
    int targetSlot,
    const std::string& soundEvent,
    bool sendChatToo)
{
    const auto slots = CollectMatchingSlots(team, targetSlot);
    if (slots.empty()) return false;

    const int64_t nowMs = NowMonotonicMs();
    const int64_t nowEpoch = NowUtcEpoch();
    const ServerTextContext srvCtx = BuildServerContext();
    const float dur = durationSec > 0.0f ? durationSec : m_config.hud.default_toast_duration_seconds;

    for (int slot : slots)
    {
        auto* st = m_slots.GetActive(slot);
        if (!st) continue;
        const auto* prof = st->steam_id64 != 0 ? m_store.FindPlayer(st->steam_id64) : nullptr;
        ResolvedDelivery item;
        item.entry_id = "manual_toast";
        item.channel = sendChatToo ? Channel::ToastAndChat : Channel::Toast;
        item.tone = tone;
        item.category = Category::Announcement;
        item.priority = Priority::High;
        item.title = title;
        item.text = text;
        item.sound_event = soundEvent;
        item.duration_seconds = dur;
        DeliverResolvedToSlot(slot, *st, prof, item, srvCtx, IsPlayerVip(slot, st->steam_id64), false, 0, nowMs, nowEpoch);
    }

    RecordRecentDelivery("manual_toast", sendChatToo ? Channel::ToastAndChat : Channel::Toast, tone, title, text);
    return true;
}

bool AdvertRuntime::TriggerPill(
    const std::string& badge,
    const std::string& title,
    const std::string& body,
    Tone tone,
    float durationSec,
    TargetTeam team,
    int targetSlot,
    const std::string& ownerKey)
{
    const auto slots = CollectMatchingSlots(team, targetSlot);
    if (slots.empty()) return false;

    const int64_t nowMs = NowMonotonicMs();
    const int64_t nowEpoch = NowUtcEpoch();
    const ServerTextContext srvCtx = BuildServerContext();
    const float dur = durationSec > 0.0f ? durationSec : m_config.hud.default_pill_duration_seconds;

    for (int slot : slots)
    {
        auto* st = m_slots.GetActive(slot);
        if (!st) continue;
        const auto* prof = st->steam_id64 != 0 ? m_store.FindPlayer(st->steam_id64) : nullptr;
        const bool isVip = IsPlayerVip(slot, st->steam_id64);
        const std::string exBadge = m_formatter.Expand(badge, srvCtx, st, prof, isVip);
        const std::string exTitle = m_formatter.Expand(title, srvCtx, st, prof, isVip);
        const std::string exBody = m_formatter.Expand(body, srvCtx, st, prof, isVip);
        if (m_hud) m_hud->ShowPill(slot, tone, exBadge, exTitle, exBody, dur, nowMs, ownerKey);
        if (m_sound) m_sound->TryPlaySound(slot, *st, m_sound->DefaultSoundForChannel(Channel::Pill), 1.0f, 1.0f, false, nowMs);
        st->PushInbox(InboxRecord{nowEpoch, "manual_pill", Channel::Pill, tone, Category::Announcement, exTitle, exBody, {}});
    }

    RecordRecentDelivery("manual_pill", Channel::Pill, tone, title, body);
    return true;
}

bool AdvertRuntime::TriggerAnnounce(
    const std::string& title,
    const std::string& subtitle,
    Tone tone,
    float durationSec,
    TargetTeam team,
    int targetSlot,
    bool useReveal)
{
    const auto slots = CollectMatchingSlots(team, targetSlot);
    if (slots.empty()) return false;

    const int64_t nowMs = NowMonotonicMs();
    const int64_t nowEpoch = NowUtcEpoch();
    const ServerTextContext srvCtx = BuildServerContext();
    const float dur = durationSec > 0.0f ? durationSec : 6.0f;

    for (int slot : slots)
    {
        auto* st = m_slots.GetActive(slot);
        if (!st) continue;
        const auto* prof = st->steam_id64 != 0 ? m_store.FindPlayer(st->steam_id64) : nullptr;
        const bool isVip = IsPlayerVip(slot, st->steam_id64);
        const std::string exTitle = m_formatter.Expand(title, srvCtx, st, prof, isVip);
        const std::string exSub = m_formatter.Expand(subtitle, srvCtx, st, prof, isVip);
        if (m_hud) m_hud->ShowAnnounce(slot, tone, exTitle, exSub, dur, useReveal);
        if (m_sound) m_sound->TryPlaySound(slot, *st, m_sound->DefaultSoundForChannel(Channel::Announce), 1.0f, 1.0f, false, nowMs);
        st->PushInbox(InboxRecord{nowEpoch, "manual_announce", Channel::Announce, tone, Category::Announcement, exTitle, exSub, {}});
    }

    RecordRecentDelivery("manual_announce", Channel::Announce, tone, title, subtitle);
    return true;
}

bool AdvertRuntime::TriggerPrompt(const BroadcastEntry& entry, TargetTeam team, int targetSlot, bool isAuto)
{
    const auto slots = CollectMatchingSlots(team, targetSlot);
    bool any = false;
    for (int slot : slots)
    {
        if (SendEntryToPlayer(slot, entry, isAuto))
            any = true;
    }
    return any;
}

bool AdvertRuntime::TriggerPrompt(
    const std::string& entryId,
    const std::string& title,
    const std::string& text,
    const std::string& actionLabel,
    const std::string& actionCommand,
    Tone tone,
    DismissBehavior dismissBehavior,
    int snoozeHours,
    TargetTeam team,
    int targetSlot,
    bool isAuto)
{
    BroadcastEntry entry;
    entry.id = entryId.empty() ? "api_prompt" : entryId;
    entry.channel = Channel::Prompt;
    entry.tone = tone;
    entry.category = Category::Tip;
    entry.priority = isAuto ? Priority::Normal : Priority::High;
    entry.title = title;
    entry.text = text;
    entry.action_label = actionLabel;
    entry.action_command = actionCommand;
    entry.dismiss_behavior = dismissBehavior;
    entry.snooze_hours = snoozeHours;
    entry.duration_seconds = m_config.hud.default_prompt_duration_seconds;
    return TriggerPrompt(entry, team, targetSlot, isAuto);
}

void AdvertRuntime::HandlePromptResponse(
    int slot,
    const std::string& entryId,
    bool accepted,
    const std::string& actionCommand,
    DismissBehavior dismissBehavior,
    int snoozeHours,
    bool isSnooze)
{
    const auto* st = m_slots.GetActive(slot);
    const uint64_t steamId = st ? st->steam_id64 : 0;

    if (accepted)
    {
        if (!entryId.empty()) m_store.RecordClick(entryId);
        if (!actionCommand.empty()) ExecuteClientActionCommand(slot, actionCommand);
    }
    else
    {
        if (!entryId.empty()) m_store.RecordDismiss(entryId);
        if (steamId != 0 && !entryId.empty())
        {
            if (isSnooze || dismissBehavior == DismissBehavior::Snooze)
                m_store.SnoozeItem(steamId, entryId, std::max(1, snoozeHours), NowUtcEpoch());
            else if (dismissBehavior == DismissBehavior::DismissForever)
                m_store.DismissForever(steamId, entryId);
        }
    }

    if (m_eventCallbacks.on_prompt_responded)
        m_eventCallbacks.on_prompt_responded(slot, steamId, entryId, accepted);
}

bool AdvertRuntime::StartCountdown(
    int seconds,
    const std::string& title,
    const std::string& subtitle,
    const std::string& startedBy,
    Tone tone)
{
    StopCountdown(false);
    const int64_t nowMs = NowMonotonicMs();
    m_countdown.Start(seconds, title, subtitle, startedBy, tone, nowMs);
    if (!m_countdown.IsActive())
        return false;

    RenderCountdownToAll(m_countdown.RemainingSeconds(nowMs),
                         m_countdown.RemainingSeconds(nowMs) >= 60 ? FormatDurationShort(m_countdown.RemainingSeconds(nowMs))
                                                                   : (std::to_string(m_countdown.RemainingSeconds(nowMs)) + "s"),
                         tone);

    if (g_pSource2ModScheduler)
    {
        m_countdownTimer = g_pSource2ModScheduler->AddTimer(
            0.20f,
            [this]() { ProcessCountdownTick(); },
            TIMER_FLAG_REPEAT);
    }

    RecordRecentDelivery("countdown", Channel::Announce, tone, title, subtitle);
    return true;
}

bool AdvertRuntime::StopCountdown(bool announce)
{
    const bool wasActive = m_countdown.IsActive();
    const std::string title = m_countdown.Title();
    m_countdown.Stop();

    if (m_countdownTimer && g_pSource2ModScheduler)
    {
        g_pSource2ModScheduler->KillTimer(m_countdownTimer);
        m_countdownTimer = nullptr;
    }

    if (m_hud)
    {
        for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
        {
            if (!m_slots.GetActive(slot)) continue;
            m_hud->HideTimer(slot);
            m_hud->HideCountdown(slot);
        }
        if (wasActive && announce)
            m_hud->BroadcastChat(TextFormatter::FormatChat("[lightred]Geri sayim iptal edildi: [default]" + title, m_config.general.enable_prefix, m_config.general.prefix));
    }
    return wasActive;
}

bool AdvertRuntime::StartPoll(const PollRequest& request, bool isAuto)
{
    if (m_poll.IsActive())
        FinishActivePoll(false);

    const int64_t nowMs = NowMonotonicMs();
    m_poll.Start(request, nowMs);
    if (!m_poll.IsActive())
        return false;

    UpdatePollTrackerForAll();

    PollUiRequest uiReq;
    uiReq.eyebrow = m_poll.Eyebrow();
    uiReq.question = m_poll.Question();
    uiReq.options = m_poll.OptionLabels();
    uiReq.duration_seconds = m_poll.RemainingSeconds(nowMs);
    uiReq.is_feedback = m_poll.IsFeedback();
    uiReq.use_mouse = m_config.hud.poll_use_mouse;
    uiReq.is_auto = isAuto;

    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
    {
        auto* st = m_slots.GetActive(slot);
        if (!st) continue;

        if (m_sound)
            m_sound->TryPlaySound(slot, *st, m_config.sound.default_poll_sound, 1.0f, 1.0f, false, nowMs);

        bool openedMenu = false;
        if (m_uiCallbacks.open_poll && (!isAuto || !(m_hud && ShouldDeferAutoMenu(m_hud->IsAnyMenuOpen(slot), true))))
            openedMenu = m_uiCallbacks.open_poll(slot, uiReq);

        if (!openedMenu && m_hud)
        {
            m_hud->SendChat(slot, TextFormatter::FormatChat(
                "[gold]" + uiReq.eyebrow + ":[default] " + uiReq.question + " [grey](!" + m_config.commands.oy + " <1-" + std::to_string(uiReq.options.size()) + ">)",
                m_config.general.enable_prefix, m_config.general.prefix));
        }
    }

    if (g_pSource2ModScheduler)
    {
        m_pollTimer = g_pSource2ModScheduler->AddTimer(
            1.0f,
            [this]() { ProcessPollTick(); },
            TIMER_FLAG_REPEAT);
    }

    RecordRecentDelivery(request.is_feedback ? "feedback" : "poll", Channel::Announce, Tone::Accent, m_poll.Eyebrow(), m_poll.Question());
    return true;
}

PollResult AdvertRuntime::StopPoll(bool announce)
{
    return FinishActivePoll(announce);
}

PollVoteOutcome AdvertRuntime::CastVote(int slot, int option1Based)
{
    auto* st = m_slots.GetActive(slot);
    if (!st)
    {
        PollVoteOutcome out;
        out.error_key = "invalid_voter";
        return out;
    }

    const PollVoteOutcome res = m_poll.CastVote(st->steam_id64, slot, option1Based, NowMonotonicMs());
    if (res.accepted)
        UpdatePollTrackerForAll();
    return res;
}

bool AdvertRuntime::StartQuickFeedback(bool isAuto)
{
    if (!m_config.feedback.enabled)
        return false;
    PollRequest req;
    req.eyebrow = "HARITA NABZI";
    req.question = m_config.feedback.question;
    req.duration_seconds = m_config.feedback.duration_seconds;
    req.started_by = "System";
    req.is_feedback = true;
    for (const auto& opt : m_config.feedback.options)
        req.options.push_back(PollOptionInput{opt, {}});
    return StartPoll(req, isAuto);
}

bool AdvertRuntime::PlayAudioClip(const std::string& clipId, TargetTeam team, int targetSlot)
{
    if (!m_sound) return false;
    const AudioClipConfig* clip = m_sound->FindAudioClip(clipId);
    if (!clip || clip->sound_event.empty()) return false;

    const auto slots = CollectMatchingSlots(team == TargetTeam::All ? clip->team : team, targetSlot);
    if (slots.empty()) return false;

    const int64_t nowMs = NowMonotonicMs();
    const ServerTextContext srvCtx = BuildServerContext();
    bool anyPlayed = false;

    for (int slot : slots)
    {
        auto* st = m_slots.GetActive(slot);
        if (!st) continue;
        if (m_sound->TryPlaySound(slot, *st, clip->sound_event, clip->volume, clip->pitch, clip->bypass_cooldown, nowMs))
            anyPlayed = true;
        const auto* prof = st->steam_id64 != 0 ? m_store.FindPlayer(st->steam_id64) : nullptr;
        const bool isVip = IsPlayerVip(slot, st->steam_id64);
        if (m_hud && (!clip->toast_title.empty() || !clip->toast_text.empty()))
        {
            m_hud->ShowToast(slot, clip->tone,
                             m_formatter.Expand(clip->toast_title, srvCtx, st, prof, isVip),
                             m_formatter.Expand(clip->toast_text, srvCtx, st, prof, isVip),
                             m_config.hud.default_toast_duration_seconds, false);
        }
        if (m_hud && !clip->chat_text.empty())
        {
            m_hud->SendChat(slot, TextFormatter::FormatChat(
                m_formatter.Expand(clip->chat_text, srvCtx, st, prof, isVip),
                m_config.general.enable_prefix, m_config.general.prefix));
        }
    }

    if (anyPlayed) m_store.RecordAudioAnnouncement();
    return anyPlayed;
}

bool AdvertRuntime::TriggerPreset(const std::string& presetId)
{
    for (const auto& p : m_config.quick_presets)
    {
        if (p.id != presetId) continue;
        if (p.countdown_seconds > 0)
            return StartCountdown(p.countdown_seconds, p.title, p.text, "Preset", p.tone);
        switch (p.channel)
        {
        case Channel::Pill:
            return TriggerPill(p.badge, p.title, p.text, p.tone, p.duration_seconds);
        case Channel::Announce:
            return TriggerAnnounce(p.title, p.text, p.tone, p.duration_seconds);
        case Channel::Chat:
            if (m_hud) m_hud->BroadcastChat(TextFormatter::FormatChat(p.text, m_config.general.enable_prefix, m_config.general.prefix));
            return true;
        case Channel::ToastAndChat:
            return TriggerToast(p.title, p.text, p.tone, p.duration_seconds, TargetTeam::All, -1, p.sound_event, true);
        default:
            return TriggerToast(p.title, p.text, p.tone, p.duration_seconds, TargetTeam::All, -1, p.sound_event, false);
        }
    }
    return false;
}

void AdvertRuntime::SetQuietMode(bool enabled)
{
    m_quietMode = enabled;
    RefreshAllAmbientWidgets();
}

void AdvertRuntime::ShowMetric(int targetSlot)
{
    const ServerTextContext srvCtx = BuildServerContext();
    const int64_t nowMs = NowMonotonicMs();
    for (int slot : CollectMatchingSlots(TargetTeam::All, targetSlot))
    {
        if (const auto* st = m_slots.GetActive(slot))
        {
            const auto* prof = st->steam_id64 != 0 ? m_store.FindPlayer(st->steam_id64) : nullptr;
            RefreshMetricForSlot(slot, srvCtx, *st, prof, IsPlayerVip(slot, st->steam_id64), nowMs);
        }
    }
}

void AdvertRuntime::ShowMetric(
    const std::string& title,
    const std::vector<SlotHudRow>& rows,
    Tone tone,
    float bar,
    const std::string& footLeftLabel,
    const std::string& footLeftValue,
    const std::string& footRightLabel,
    const std::string& footRightValue,
    TargetTeam team,
    int targetSlot)
{
    if (!m_hud) return;
    for (int slot : CollectMatchingSlots(team, targetSlot))
        m_hud->ShowMetric(slot, title, rows, tone, bar, footLeftLabel, footLeftValue, footRightLabel, footRightValue);
}

void AdvertRuntime::ShowKeyHints(int targetSlot)
{
    const ServerTextContext srvCtx = BuildServerContext();
    const int64_t nowMs = NowMonotonicMs();
    for (int slot : CollectMatchingSlots(TargetTeam::All, targetSlot))
    {
        if (const auto* st = m_slots.GetActive(slot))
        {
            const auto* prof = st->steam_id64 != 0 ? m_store.FindPlayer(st->steam_id64) : nullptr;
            RefreshKeyHintsForSlot(slot, srvCtx, *st, prof, IsPlayerVip(slot, st->steam_id64), nowMs);
        }
    }
}

void AdvertRuntime::ShowKeyHints(
    const std::string& title,
    const std::vector<KeyHintItem>& items,
    Tone tone,
    const std::string& tag,
    const std::string& footer,
    TargetTeam team,
    int targetSlot)
{
    if (!m_hud) return;
    for (int slot : CollectMatchingSlots(team, targetSlot))
        m_hud->ShowKeyHints(slot, title, items, tone, tag, footer);
}

void AdvertRuntime::ShowSummary(
    const std::string& title,
    const std::vector<SlotHudRow>& rows,
    Tone tone,
    float sec,
    float bar,
    const std::string& footLeftLabel,
    const std::string& footLeftValue,
    const std::string& footRightLabel,
    const std::string& footRightValue,
    TargetTeam team,
    int targetSlot)
{
    if (!m_hud) return;
    const int64_t nowMs = NowMonotonicMs();
    for (int slot : CollectMatchingSlots(team, targetSlot))
        m_hud->ShowSummary(slot, title, rows, tone, sec, nowMs, bar, footLeftLabel, footLeftValue, footRightLabel, footRightValue);
}

bool AdvertRuntime::ExecutePushPayload(const PushPayload& payload, std::string& outMessage)
{
    const std::string& act = payload.action;
    if (act == "toast")
    {
        const bool ok = TriggerToast(payload.title, payload.text, payload.tone, payload.duration_seconds, payload.team, payload.target_slot);
        outMessage = ok ? "toast delivered" : "no matching recipients";
        return ok;
    }
    if (act == "pill")
    {
        const bool ok = TriggerPill(payload.badge, payload.title, payload.text, payload.tone, payload.duration_seconds, payload.team, payload.target_slot);
        outMessage = ok ? "pill delivered" : "no matching recipients";
        return ok;
    }
    if (act == "announce")
    {
        const bool ok = TriggerAnnounce(payload.title, payload.subtitle.empty() ? payload.text : payload.subtitle, payload.tone, payload.duration_seconds, payload.team, payload.target_slot);
        outMessage = ok ? "announce delivered" : "no matching recipients";
        return ok;
    }
    if (act == "countdown")
    {
        const int sec = payload.seconds > 0 ? payload.seconds : static_cast<int>(payload.duration_seconds);
        const bool ok = StartCountdown(sec > 0 ? sec : 10, payload.title, payload.subtitle.empty() ? payload.text : payload.subtitle, "Push", payload.tone);
        outMessage = ok ? "countdown started" : "countdown failed";
        return ok;
    }
    if (act == "stop_countdown")
    {
        const bool ok = StopCountdown(true);
        outMessage = ok ? "countdown stopped" : "no active countdown";
        return ok;
    }
    if (act == "poll")
    {
        PollRequest req;
        req.eyebrow = payload.badge.empty() ? "CANLI ANKET" : payload.badge;
        req.question = payload.question.empty() ? payload.title : payload.question;
        req.duration_seconds = payload.seconds > 0 ? payload.seconds : 30;
        req.min_win_percent = static_cast<float>(payload.min_win_percent);
        req.started_by = "Push";
        for (const auto& opt : payload.options)
            req.options.push_back(PollOptionInput{opt, {}});
        const bool ok = StartPoll(req, false);
        outMessage = ok ? "poll started" : "poll failed";
        return ok;
    }
    if (act == "stop_poll")
    {
        if (!m_poll.IsActive()) { outMessage = "no active poll"; return false; }
        StopPoll(true);
        outMessage = "poll stopped";
        return true;
    }
    if (act == "audio")
    {
        const bool ok = PlayAudioClip(payload.clip_id, payload.team, payload.target_slot);
        outMessage = ok ? "audio clip played" : "audio clip not found or no recipients";
        return ok;
    }
    if (act == "quiet_mode")
    {
        SetQuietMode(payload.quiet_mode);
        outMessage = payload.quiet_mode ? "quiet_mode enabled" : "quiet_mode disabled";
        return true;
    }
    if (act == "metric")
    {
        std::vector<SlotHudRow> rows;
        if (!payload.value.empty())
            rows.push_back(SlotHudRow{payload.subtitle.empty() ? "Value" : payload.subtitle, "", payload.value, payload.tone, -1.0f, false});
        ShowMetric(payload.title, rows, payload.tone, -1.0f, {}, {}, {}, {}, payload.team, payload.target_slot);
        outMessage = "metric updated";
        return true;
    }
    if (act == "keyhints")
    {
        ShowKeyHints(payload.title, payload.items, payload.tone, payload.badge, payload.subtitle, payload.team, payload.target_slot);
        outMessage = "keyhints updated";
        return true;
    }
    if (act == "summary")
    {
        std::vector<SlotHudRow> rows;
        if (!payload.text.empty())
            rows.push_back(SlotHudRow{payload.subtitle.empty() ? "Info" : payload.subtitle, "", payload.text, payload.tone, -1.0f, false});
        ShowSummary(payload.title, rows, payload.tone, payload.duration_seconds, -1.0f, {}, {}, {}, {}, payload.team, payload.target_slot);
        outMessage = "summary displayed";
        return true;
    }
    if (act == "quickgrid")
    {
        if (!m_uiCallbacks.open_quickgrid) { outMessage = "quickgrid callback unavailable"; return false; }
        bool any = false;
        for (int slot : CollectMatchingSlots(payload.team, payload.target_slot))
        {
            if (m_uiCallbacks.open_quickgrid(slot, payload.title, payload.tiles))
                any = true;
        }
        outMessage = any ? "quickgrid opened" : "no recipients";
        return any;
    }
    if (act == "nextad")
    {
        const bool ok = BroadcastNextScheduled(true);
        outMessage = ok ? "next broadcast sent" : "no eligible broadcast";
        return ok;
    }

    outMessage = "unknown push action: " + act;
    return false;
}

void AdvertRuntime::SetPlayerHudEnabled(int slot, bool enabled)
{
    auto* st = m_slots.GetActive(slot);
    if (!st || st->steam_id64 == 0) return;
    m_store.SetHudEnabled(st->steam_id64, enabled);
    if (!enabled && m_hud)
        m_hud->OnPlayerOptOut(slot);
    else if (enabled)
        RefreshAllAmbientWidgets();
}

bool AdvertRuntime::TogglePlayerCategoryMute(int slot, Category cat)
{
    auto* st = m_slots.GetActive(slot);
    if (!st || st->steam_id64 == 0) return false;
    const bool muted = m_store.ToggleCategoryMute(st->steam_id64, cat);
    if (muted && slot >= 0 && slot < SlotStateTable::kMaxSlots)
    {
        const int64_t nowMs = NowMonotonicMs();
        const auto& lastId = m_lastDeliveredEntryId[static_cast<size_t>(slot)];
        if (!lastId.empty() && (nowMs - m_lastDeliveredEntryMs[static_cast<size_t>(slot)]) <= 60000LL)
            m_store.RecordOptOutAfter(lastId);
    }
    return muted;
}

void AdvertRuntime::SetPlayerSoundsMuted(int slot, bool muted)
{
    if (auto* st = m_slots.GetActive(slot); st && st->steam_id64 != 0)
        m_store.SetSoundsMuted(st->steam_id64, muted);
}

void AdvertRuntime::SetPlayerLanguage(int slot, const std::string& lang)
{
    if (auto* st = m_slots.GetActive(slot))
    {
        const std::string norm = NormalizeLangCode(lang);
        st->language = norm.empty() ? m_config.general.default_language : norm;
        if (st->steam_id64 != 0)
            m_store.SetLanguageOverride(st->steam_id64, norm);
        if (g_pSource2ModTranslations)
        {
            const int langIdx = norm.empty() ? -1 : g_pSource2ModTranslations->FindLanguage(norm.c_str());
            g_pSource2ModTranslations->SetPlayerLanguage(CPlayerSlot(slot), langIdx);
        }
    }
}

void AdvertRuntime::MarkChangelogSeen(int slot)
{
    if (auto* st = m_slots.GetActive(slot); st && st->steam_id64 != 0)
        m_store.SetLastSeenChangelogVersion(st->steam_id64, m_config.changelog.current_version);
}

std::vector<InboxRecord> AdvertRuntime::GetPlayerInbox(int slot) const
{
    const auto* st = m_slots.GetActive(slot);
    if (!st) return {};
    return std::vector<InboxRecord>(st->inbox.begin(), st->inbox.end());
}

LiveStateSnapshot AdvertRuntime::BuildStateSnapshot() const
{
    LiveStateSnapshot snap;
    snap.updated_epoch = NowUtcEpoch();
    snap.customhud_connected = m_hud && m_hud->HasCustomhud();
    snap.quiet_mode = m_quietMode;
    snap.current_map = m_currentMap;
    snap.round_phase = m_phase;

    int online = 0;
    int deferredTotal = 0;
    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
    {
        if (const auto* st = m_slots.GetActive(slot))
        {
            ++online;
            deferredTotal += static_cast<int>(st->deferred_queue.size());
        }
    }
    snap.online_players = online;
    snap.deferred_queue_size = deferredTotal;

    const int64_t nowMs = NowMonotonicMs();
    if (m_poll.IsActive())
    {
        snap.active_poll.active = true;
        snap.active_poll.question = m_poll.Question();
        snap.active_poll.options = m_poll.OptionLabels();
        snap.active_poll.counts = m_poll.Counts();
        snap.active_poll.total_votes = m_poll.TotalVotes();
        snap.active_poll.remaining_seconds = m_poll.RemainingSeconds(nowMs);
        snap.active_poll.is_feedback = m_poll.IsFeedback();
    }
    if (m_countdown.IsActive())
    {
        snap.active_countdown.active = true;
        snap.active_countdown.title = m_countdown.Title();
        snap.active_countdown.remaining_seconds = m_countdown.RemainingSeconds(nowMs);
        snap.active_countdown.total_seconds = m_countdown.TotalSeconds();
    }

    snap.recent_deliveries.assign(m_recentDeliveries.begin(), m_recentDeliveries.end());
    return snap;
}

bool AdvertRuntime::SimulateEntry(const std::string& entryIdOrIndex, DryRunReport& outReport) const
{
    for (const auto& entry : m_config.broadcasts.entries)
    {
        if (entry.id == entryIdOrIndex)
        {
            outReport = SimulateEntry(entry);
            return true;
        }
    }
    char* endp = nullptr;
    long idx = std::strtol(entryIdOrIndex.c_str(), &endp, 10);
    if (endp && *endp == '\0' && idx >= 1 && static_cast<size_t>(idx) <= m_config.broadcasts.entries.size())
    {
        outReport = SimulateEntry(m_config.broadcasts.entries[static_cast<size_t>(idx - 1)]);
        return true;
    }
    return false;
}

DryRunReport AdvertRuntime::SimulateEntry(const BroadcastEntry& entry) const
{
    const RuleContext ctx = BuildRuleContext(NowMonotonicMs(), NowUtcEpoch());
    return RuleEngine::SimulateBroadcast(entry, ctx, m_config.budget, m_slots, m_store.Players(), BuildPermissionChecker());
}

std::string AdvertRuntime::BuildDiagnosticsReport() const
{
    const LiveStateSnapshot snap = BuildStateSnapshot();
    std::ostringstream ss;
    ss << "=== s2m-advertsystem Diagnostics ===\n";
    ss << "Loaded: " << (m_loaded ? "yes" : "no")
       << " | QuietMode: " << (m_quietMode ? "ON" : "OFF")
       << " | CustomHUD: " << (snap.customhud_connected ? "Connected" : "Fallback") << "\n";
    ss << "Map: " << (m_currentMap.empty() ? "-" : m_currentMap)
       << " | Phase: " << ToString(m_phase)
       << " | Round: " << m_currentRound
       << " | Online: " << snap.online_players
       << " | Deferred: " << snap.deferred_queue_size << "\n";
    ss << "Entries: " << m_config.broadcasts.entries.size()
       << " | Presets: " << m_config.quick_presets.size()
       << " | Clips: " << m_config.audio.clips.size()
       << " | TotalDeliveries: " << m_store.Analytics().total_deliveries << "\n";
    ss << "ConfigPath: " << m_configPath << "\n";
    if (!m_store.LastError().empty())
        ss << "StorageWarning: " << m_store.LastError() << "\n";
    return ss.str();
}

std::vector<DeliveryRecordSnapshot> AdvertRuntime::ReplayHistory() const
{
    return std::vector<DeliveryRecordSnapshot>(m_recentDeliveries.begin(), m_recentDeliveries.end());
}

bool AdvertRuntime::ReplayHistoryItem(size_t index, TargetTeam team, int targetSlot)
{
    if (index >= m_recentDeliveries.size()) return false;
    const auto& rec = m_recentDeliveries[index];
    switch (rec.channel)
    {
    case Channel::Pill:
        return TriggerPill("REPLAY", rec.title, rec.text, rec.tone, 0.0f, team, targetSlot);
    case Channel::Announce:
        return TriggerAnnounce(rec.title, rec.text, rec.tone, 0.0f, team, targetSlot);
    case Channel::Chat:
        if (m_hud) m_hud->BroadcastChat(TextFormatter::FormatChat(rec.text, m_config.general.enable_prefix, m_config.general.prefix));
        return true;
    default:
        return TriggerToast(rec.title, rec.text, rec.tone, 0.0f, team, targetSlot, {}, rec.channel == Channel::ToastAndChat);
    }
}

bool AdvertRuntime::HasPermission(int slot, const std::string& permission) const
{
    if (permission.empty()) return true;
    if (slot < 0) return true; // server console
    if (!g_pSource2ModPermissions) return false;
    uint64_t steamId = 0;
    if (const auto* st = m_slots.GetActive(slot))
        steamId = st->steam_id64;
    if (steamId == 0)
        steamId = ResolveSteamId(slot, nullptr);
    if (steamId == 0) return false;
    return g_pSource2ModPermissions->HasPermission(steamId, permission.c_str());
}

bool AdvertRuntime::HasAdminPermission(int slot) const
{
    return HasPermission(slot, m_config.commands.admin_permission);
}

bool AdvertRuntime::IsPlayerVip(int slot, uint64_t steamId) const
{
    if (!g_pSource2ModPermissions) return false;
    if (steamId == 0 && slot >= 0)
    {
        if (const auto* st = m_slots.GetActive(slot))
            steamId = st->steam_id64;
        if (steamId == 0)
            steamId = ResolveSteamId(slot, nullptr);
    }
    if (steamId == 0) return false;
    return g_pSource2ModPermissions->HasPermission(steamId, "vip");
}

ServerTextContext AdvertRuntime::BuildServerContext() const
{
    ServerTextContext ctx;
    const int64_t nowEpoch = NowUtcEpoch();
    int wday = 0, mins = 0;
    std::tm localTm{};
    GetLocalCalendar(nowEpoch, wday, mins, localTm);

    ctx.time_str = FormatTm(localTm, "%H:%M:%S");
    ctx.short_time_str = FormatTm(localTm, "%H:%M");
    ctx.date_str = FormatTm(localTm, "%d.%m.%Y");
    ctx.datetime_str = FormatTm(localTm, "%d.%m.%Y %H:%M");
    ctx.map_name = m_currentMap.empty() ? "unknown" : m_currentMap;
    ctx.domain = m_config.general.server_domain;
    ctx.discord = m_config.general.discord_invite;
    ctx.website = m_config.general.website_url;
    ctx.prefix = m_config.general.prefix;
    ctx.round = m_currentRound;
    ctx.changelog_version = m_config.changelog.current_version;

    if (!m_config.general.server_name_override.empty())
    {
        ctx.server_name = m_config.general.server_name_override;
    }
    else if (g_pSource2ModConVars)
    {
        const uint16 idx = g_pSource2ModConVars->GetConvarAccessIndexByName("hostname");
        if (idx != SOURCE2MOD_INVALID_CONVAR_INDEX)
        {
            if (const char* hn = g_pSource2ModConVars->GetString(idx); hn && hn[0] != '\0')
                ctx.server_name = hn;
        }
    }
    if (ctx.server_name.empty()) ctx.server_name = "Counter-Strike 2";

    if (g_pSource2ModMaps)
    {
        if (const char* nm = g_pSource2ModMaps->GetNextMap(); nm && nm[0] != '\0')
            ctx.nextmap = nm;
    }
    if (ctx.nextmap.empty()) ctx.nextmap = "-";

    CGlobalVars* gv = (g_pSource2ModAPI ? g_pSource2ModAPI->GetGlobalVars() : nullptr);
    ctx.max_players = (gv && gv->maxClients > 0) ? gv->maxClients : 64;

    int humans = 0, bots = 0, t = 0, ct = 0, spec = 0;
    for (int slot = 0; slot < ctx.max_players && slot < SlotStateTable::kMaxSlots; ++slot)
    {
        CCSPlayerController* ctrl = CBasePlayerController::FromSlot(slot);
        if (!ctrl || !ctrl->IsConnected()) continue;
        if (ctrl->IsBot()) { ++bots; continue; }
        ++humans;
        const int team = static_cast<int>(ctrl->m_iTeamNum());
        if (team == 2) ++t;
        else if (team == 3) ++ct;
        else ++spec;
    }
    ctx.players = humans;
    ctx.bots = bots;
    ctx.t_count = t;
    ctx.ct_count = ct;
    ctx.spec_count = spec;

    if (g_pSource2ModConVars)
    {
        const uint16 tlIdx = g_pSource2ModConVars->GetConvarAccessIndexByName("mp_timelimit");
        if (tlIdx != SOURCE2MOD_INVALID_CONVAR_INDEX)
        {
            const float limitMin = g_pSource2ModConVars->GetFloat(tlIdx);
            if (limitMin > 0.0f && m_mapStartTimeMs > 0)
            {
                const int64_t elapsedSec = std::max<int64_t>(0, (NowMonotonicMs() - m_mapStartTimeMs) / 1000LL);
                const int64_t remSec = std::max<int64_t>(0, static_cast<int64_t>(limitMin * 60.0f) - elapsedSec);
                ctx.timeleft = FormatDurationShort(remSec);
            }
        }
    }
    if (ctx.timeleft.empty()) ctx.timeleft = "-";
    if (ctx.top_player.empty()) ctx.top_player = "-";

    for (const auto& target : m_config.countdown_targets)
    {
        if (target.id.empty()) continue;
        int64_t targetEpoch = target.target_epoch_utc;
        if (targetEpoch <= 0 && !target.target_utc.empty())
            RuleEngine::TryParseIso8601Utc(target.target_utc, targetEpoch);
        if (targetEpoch <= 0) continue;

        std::string keyUpper;
        keyUpper.reserve(target.id.size());
        for (unsigned char c : target.id)
            keyUpper.push_back(static_cast<char>(std::toupper(c)));

        const int64_t rem = targetEpoch - nowEpoch;
        ctx.countdowns[keyUpper] = rem > 0 ? FormatDurationShort(rem) : target.finished_text;
    }

    return ctx;
}

std::string AdvertRuntime::ExpandForSlot(std::string_view tpl, int slot) const
{
    const ServerTextContext srvCtx = BuildServerContext();
    const auto* st = m_slots.GetActive(slot);
    const auto* prof = (st && st->steam_id64 != 0) ? m_store.FindPlayer(st->steam_id64) : nullptr;
    return m_formatter.Expand(tpl, srvCtx, st, prof, IsPlayerVip(slot, st ? st->steam_id64 : 0));
}

void AdvertRuntime::StartRepeatingTimers()
{
    if (!g_pSource2ModScheduler) return;

    if (m_config.broadcasts.enabled && m_config.broadcasts.interval_seconds >= 5)
    {
        m_rotationTimer = g_pSource2ModScheduler->AddTimer(
            static_cast<float>(m_config.broadcasts.interval_seconds),
            [this]() { ProcessRotationTick(); },
            TIMER_FLAG_REPEAT);
    }

    m_welcomeTimer = g_pSource2ModScheduler->AddTimer(1.0f, [this]() { ProcessWelcomeTick(); }, TIMER_FLAG_REPEAT);
    m_deferredTimer = g_pSource2ModScheduler->AddTimer(2.0f, [this]() { ProcessDeferredSweepTick(); }, TIMER_FLAG_REPEAT);

    if (m_config.hud.enable_live_ticker && m_config.hud.ticker_rotate_seconds >= 3)
    {
        m_tickerTimer = g_pSource2ModScheduler->AddTimer(
            static_cast<float>(m_config.hud.ticker_rotate_seconds),
            [this]() { ProcessTickerTick(); },
            TIMER_FLAG_REPEAT);
    }

    m_mapEndTimer = g_pSource2ModScheduler->AddTimer(15.0f, [this]() { ProcessMapEndCheckTick(); }, TIMER_FLAG_REPEAT);

    const float snapSec = static_cast<float>(std::max(5, m_config.general.snapshot_interval_seconds));
    m_snapshotTimer = g_pSource2ModScheduler->AddTimer(snapSec, [this]() { ProcessSnapshotFlushTick(); }, TIMER_FLAG_REPEAT);

    if (m_config.hud.enable_metric_widget || m_config.hud.enable_keyhints_widget || m_config.hud.show_brand_corner)
    {
        const float ambSec = static_cast<float>(std::clamp(m_config.hud.metric_refresh_seconds, 3, 120));
        m_ambientTimer = g_pSource2ModScheduler->AddTimer(ambSec, [this]() { ProcessAmbientRefreshTick(); }, TIMER_FLAG_REPEAT);
    }
}

void AdvertRuntime::StopRepeatingTimers()
{
    if (!g_pSource2ModScheduler) return;
    auto kill = [](Timer*& t) {
        if (t) { g_pSource2ModScheduler->KillTimer(t); t = nullptr; }
    };
    kill(m_rotationTimer);
    kill(m_welcomeTimer);
    kill(m_deferredTimer);
    kill(m_tickerTimer);
    kill(m_mapEndTimer);
    kill(m_snapshotTimer);
    kill(m_ambientTimer);
}

void AdvertRuntime::StopAllTimers()
{
    StopRepeatingTimers();
    if (!g_pSource2ModScheduler) return;
    if (m_countdownTimer) { g_pSource2ModScheduler->KillTimer(m_countdownTimer); m_countdownTimer = nullptr; }
    if (m_pollTimer) { g_pSource2ModScheduler->KillTimer(m_pollTimer); m_pollTimer = nullptr; }
}

void AdvertRuntime::HookGameEvents()
{
    if (!g_pSource2ModEvents) return;
    auto add = [this](const char* name, GameEventHandler fn) {
        const Source2ModHookId id = g_pSource2ModEvents->HookGameEvent(name, std::move(fn), true);
        if (id != 0) m_eventHooks.push_back(id);
    };

    add("round_start", [this](IGameEvent*, bool, bool&) -> Action {
        CCSGameRules* rules = g_pSource2ModEntities ? g_pSource2ModEntities->GetGameRules() : nullptr;
        const bool isWarmup = rules ? rules->m_bWarmupPeriod() : false;
        m_phase = isWarmup ? MatchPhase::Warmup : MatchPhase::FreezeTime;
        if (!isWarmup) ++m_currentRound;
        SyncAllSlotsFromEngine();
        const int64_t nowMs = NowMonotonicMs();
        const int64_t nowEpoch = NowUtcEpoch();
        for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
            FlushDeferredForSlot(slot, nowMs, nowEpoch);
        RefreshAllAmbientWidgets();
        return Action::Ignore;
    });

    add("round_freeze_end", [this](IGameEvent*, bool, bool&) -> Action {
        m_phase = MatchPhase::LiveRound;
        RefreshAllAmbientWidgets();
        return Action::Ignore;
    });

    add("round_end", [this](IGameEvent*, bool, bool&) -> Action {
        m_phase = MatchPhase::RoundEnd;
        const int64_t nowMs = NowMonotonicMs();
        const int64_t nowEpoch = NowUtcEpoch();
        for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
            FlushDeferredForSlot(slot, nowMs, nowEpoch);
        RefreshAllAmbientWidgets();
        return Action::Ignore;
    });

    add("player_death", [this](IGameEvent* ev, bool, bool&) -> Action {
        const int64_t nowMs = NowMonotonicMs();
        if (auto* victim = ResolveEventPlayer(ev, "userid"))
        {
            const int vSlot = victim->GetSlot();
            if (auto* st = m_slots.GetActive(vSlot))
            {
                st->is_alive = false;
                st->last_combat_ms = nowMs;
            }
            FlushDeferredForSlot(vSlot, nowMs, NowUtcEpoch());
        }
        if (auto* attacker = ResolveEventPlayer(ev, "attacker"))
        {
            if (auto* st = m_slots.GetActive(attacker->GetSlot()))
                st->last_combat_ms = nowMs;
        }
        return Action::Ignore;
    });

    add("player_hurt", [this](IGameEvent* ev, bool, bool&) -> Action {
        const int64_t nowMs = NowMonotonicMs();
        if (auto* victim = ResolveEventPlayer(ev, "userid"))
            if (auto* st = m_slots.GetActive(victim->GetSlot())) st->last_combat_ms = nowMs;
        if (auto* attacker = ResolveEventPlayer(ev, "attacker"))
            if (auto* st = m_slots.GetActive(attacker->GetSlot())) st->last_combat_ms = nowMs;
        return Action::Ignore;
    });

    add("weapon_fire", [this](IGameEvent* ev, bool, bool&) -> Action {
        const int64_t nowMs = NowMonotonicMs();
        if (auto* shooter = ResolveEventPlayer(ev, "userid"))
            if (auto* st = m_slots.GetActive(shooter->GetSlot())) st->last_combat_ms = nowMs;
        return Action::Ignore;
    });
}

void AdvertRuntime::UnhookGameEvents()
{
    if (g_pSource2ModEvents)
    {
        for (const Source2ModHookId id : m_eventHooks)
            g_pSource2ModEvents->UnhookGameEvent(id);
    }
    m_eventHooks.clear();
}

void AdvertRuntime::ProcessRotationTick()
{
    BroadcastNextScheduled(false);
}

void AdvertRuntime::ProcessWelcomeTick()
{
    const int64_t nowEpoch = NowUtcEpoch();
    const int64_t nowMs = NowMonotonicMs();
    const ServerTextContext srvCtx = BuildServerContext();

    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
    {
        auto* st = m_slots.GetActive(slot);
        if (!st) continue;
        const auto* prof = st->steam_id64 != 0 ? m_store.FindPlayer(st->steam_id64) : nullptr;
        const bool isVip = IsPlayerVip(slot, st->steam_id64);

        if (!st->welcomed && m_config.welcome.enabled && nowEpoch >= st->welcome_due_epoch)
        {
            st->welcomed = true;
            const std::string mode = ToLowerAscii(m_config.welcome.mode);
            const std::string title = m_formatter.Expand(m_config.welcome.title, srvCtx, st, prof, isVip);
            const std::string msg = m_formatter.Expand(m_config.welcome.message, srvCtx, st, prof, isVip);
            const std::string chatMsg = m_formatter.Expand(m_config.welcome.chat_message, srvCtx, st, prof, isVip);

            if (m_hud && (mode == "toast" || mode == "toast+chat"))
                m_hud->ShowToast(slot, m_config.welcome.tone, title, msg, m_config.welcome.duration_seconds, mode == "toast");
            if (m_hud && (mode == "chat" || mode == "toast+chat") && !chatMsg.empty())
                m_hud->SendChat(slot, TextFormatter::FormatChat(chatMsg, m_config.general.enable_prefix, m_config.general.prefix));
            if (mode == "motd" && m_uiCallbacks.open_motd)
                m_uiCallbacks.open_motd(slot, true);
            if (m_sound && !m_config.welcome.sound_event.empty())
                m_sound->TryPlaySound(slot, *st, m_config.welcome.sound_event, 1.0f, 1.0f, true, nowMs);

            RefreshAmbientWidgetsForSlot(slot, srvCtx, *st, prof, isVip, nowMs);
        }

        if (st->welcomed && !m_changelogNotified[static_cast<size_t>(slot)] &&
            m_config.changelog.enabled && m_config.changelog.notify_on_join &&
            nowEpoch >= (st->connected_at_epoch + std::max(1, m_config.changelog.notify_delay_seconds)))
        {
            m_changelogNotified[static_cast<size_t>(slot)] = true;
            const std::string seen = prof ? prof->last_seen_changelog_version : std::string{};
            if (seen != m_config.changelog.current_version && m_hud)
            {
                m_hud->ShowToast(slot, m_config.changelog.tone,
                                 m_formatter.Expand(m_config.changelog.notify_title, srvCtx, st, prof, isVip),
                                 m_formatter.Expand(m_config.changelog.notify_message, srvCtx, st, prof, isVip),
                                 6.0f, true);
            }
        }
    }
}

void AdvertRuntime::ProcessDeferredSweepTick()
{
    const int64_t nowMs = NowMonotonicMs();
    const int64_t nowEpoch = NowUtcEpoch();
    if (m_hud) m_hud->TickSlotExpirations(nowMs);
    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
        FlushDeferredForSlot(slot, nowMs, nowEpoch);
}

void AdvertRuntime::ProcessTickerTick()
{
    if (!m_hud || !m_config.hud.enable_live_ticker || m_quietMode || m_config.hud.ticker_items.empty())
        return;

    const std::string& tpl = m_config.hud.ticker_items[m_tickerCursor % m_config.hud.ticker_items.size()];
    m_tickerCursor = (m_tickerCursor + 1) % m_config.hud.ticker_items.size();

    const int64_t nowMs = NowMonotonicMs();
    const ServerTextContext srvCtx = BuildServerContext();
    const float dur = static_cast<float>(std::max(3, m_config.hud.ticker_rotate_seconds));

    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
    {
        const auto* st = m_slots.GetActive(slot);
        if (!st) continue;
        if (!RuleEngine::IsVisibilitySatisfied(m_config.hud.ticker_visibility, m_phase,
                                               static_cast<float>(m_config.budget.combat_safe_seconds),
                                               st->is_alive, st->team, nowMs, st->last_combat_ms))
            continue;
        const auto* prof = st->steam_id64 != 0 ? m_store.FindPlayer(st->steam_id64) : nullptr;
        const std::string expanded = m_formatter.Expand(tpl, srvCtx, st, prof, IsPlayerVip(slot, st->steam_id64));
        m_hud->AddTickerFeed(slot, Tone::Info, m_config.hud.ticker_badge, expanded, dur);
    }
}

void AdvertRuntime::ProcessMapEndCheckTick()
{
    if (!g_pSource2ModConVars || m_mapStartTimeMs <= 0) return;
    const uint16 tlIdx = g_pSource2ModConVars->GetConvarAccessIndexByName("mp_timelimit");
    if (tlIdx == SOURCE2MOD_INVALID_CONVAR_INDEX) return;

    const float limitMin = g_pSource2ModConVars->GetFloat(tlIdx);
    if (limitMin <= 0.0f) return;

    const int64_t elapsedSec = std::max<int64_t>(0, (NowMonotonicMs() - m_mapStartTimeMs) / 1000LL);
    const int64_t remSec = static_cast<int64_t>(limitMin * 60.0f) - elapsedSec;
    if (remSec <= 0) return;

    if (!m_mapEndNoticeSent && m_config.feedback.map_ending_notice_enabled &&
        remSec <= m_config.feedback.map_ending_notice_seconds)
    {
        m_mapEndNoticeSent = true;
        TriggerToast("Harita Degisiyor", m_config.feedback.map_ending_notice_text, Tone::Warn, 7.0f, TargetTeam::All, -1, {}, true);
    }

    if (!m_autoFeedbackTriggered && m_config.feedback.enabled &&
        m_config.feedback.auto_trigger_before_map_end && !m_poll.IsActive() &&
        remSec <= m_config.feedback.trigger_before_map_end_seconds)
    {
        m_autoFeedbackTriggered = true;
        StartQuickFeedback(true);
    }
}

void AdvertRuntime::ProcessSnapshotFlushTick()
{
    if (m_hud) m_hud->OnAllPluginsLoaded();
    const LiveStateSnapshot snap = BuildStateSnapshot();
    m_store.FlushIfDirty(&snap, true);
}

void AdvertRuntime::ProcessAmbientRefreshTick()
{
    RefreshAllAmbientWidgets();
}

void AdvertRuntime::ProcessCountdownTick()
{
    if (!m_countdown.IsActive()) return;
    const int64_t nowMs = NowMonotonicMs();
    const CountdownTick tick = m_countdown.Step(nowMs);
    if (tick.finished)
    {
        const std::string title = m_countdown.Title();
        StopCountdown(false);
        TriggerToast(title, "Sure doldu!", Tone::Ok, 5.0f, TargetTeam::All, -1, m_config.sound.default_countdown_finish_sound, true);
        return;
    }
    if (tick.sec_changed || tick.step_changed)
    {
        RenderCountdownToAll(tick.remaining_sec, tick.formatted_time, tick.tone);
        if (tick.sec_changed && tick.remaining_sec <= 5 && m_sound)
        {
            for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
            {
                if (auto* st = m_slots.GetActive(slot))
                    m_sound->TryPlaySound(slot, *st, m_config.sound.default_countdown_tick_sound, 1.0f, 1.0f, true, nowMs);
            }
        }
    }
}

void AdvertRuntime::ProcessPollTick()
{
    if (!m_poll.IsActive()) return;
    const int64_t nowMs = NowMonotonicMs();
    if (m_poll.IsExpired(nowMs))
    {
        FinishActivePoll(true);
        return;
    }
    UpdatePollTrackerForAll();
}

void AdvertRuntime::SyncAllSlotsFromEngine()
{
    CGlobalVars* gv = (g_pSource2ModAPI ? g_pSource2ModAPI->GetGlobalVars() : nullptr);
    const int maxClients = (gv && gv->maxClients > 0) ? std::min(gv->maxClients, SlotStateTable::kMaxSlots) : SlotStateTable::kMaxSlots;
    for (int slot = 0; slot < maxClients; ++slot)
    {
        CCSPlayerController* ctrl = CBasePlayerController::FromSlot(slot);
        if (!ctrl || !ctrl->IsConnected() || (m_config.general.skip_bots && ctrl->IsBot()))
        {
            if (auto* st = m_slots.GetActive(slot))
                st->Reset(slot);
            continue;
        }
        if (!m_slots.GetActive(slot))
            OnClientPutInServer(slot, true);
        else
            SyncSlotFromController(slot);
    }
}

void AdvertRuntime::SyncSlotFromController(int slot)
{
    auto* st = m_slots.GetActive(slot);
    if (!st) return;
    CCSPlayerController* ctrl = CBasePlayerController::FromSlot(slot);
    if (!ctrl || !ctrl->IsConnected()) return;
    if (st->steam_id64 == 0) st->steam_id64 = ResolveSteamId(slot, ctrl);
    if (const char* nm = ctrl->GetPlayerName(); nm && nm[0] != '\0') st->name = nm;
    st->team = static_cast<int>(ctrl->m_iTeamNum());
    st->ping = static_cast<int>(ctrl->m_iPing());
    st->is_alive = ctrl->GetHealth() > 0;
}

void AdvertRuntime::FlushDeferredForSlot(int slot, int64_t nowMs, int64_t nowUtcEpoch)
{
    auto* st = m_slots.GetActive(slot);
    if (!st || st->deferred_queue.empty()) return;

    const float combatSafeSec = static_cast<float>(m_config.budget.combat_safe_seconds);
    auto ready = st->PopReadyDeferred(nowMs, [this, st, combatSafeSec, nowMs](Visibility vis) {
        return RuleEngine::IsVisibilitySatisfied(vis, m_phase, combatSafeSec, st->is_alive, st->team, nowMs, st->last_combat_ms);
    });
    if (ready.empty()) return;

    const ServerTextContext srvCtx = BuildServerContext();
    const auto* prof = st->steam_id64 != 0 ? m_store.FindPlayer(st->steam_id64) : nullptr;
    const bool isVip = IsPlayerVip(slot, st->steam_id64);

    for (const auto& def : ready)
    {
        ResolvedDelivery item;
        item.entry_id = def.entry_id;
        item.channel = def.channel;
        item.tone = def.tone;
        item.category = def.category;
        item.priority = def.priority;
        item.title = def.title;
        item.text = def.text;
        item.action_label = def.accept_label;
        item.action_command = def.action_command;
        item.dismiss_behavior = def.dismiss_behavior;
        item.snooze_hours = def.snooze_hours;
        item.sound_event = def.sound_event;
        item.duration_seconds = def.duration_seconds;
        item.coalesce_count = def.coalesce_count;
        DeliverResolvedToSlot(slot, *st, prof, item, srvCtx, isVip, true, FindEntryCooldownSeconds(def.entry_id), nowMs, nowUtcEpoch);
    }
}

void AdvertRuntime::RefreshAllAmbientWidgets()
{
    if (!m_hud) return;
    const ServerTextContext srvCtx = BuildServerContext();
    const int64_t nowMs = NowMonotonicMs();
    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
    {
        const auto* st = m_slots.GetActive(slot);
        if (!st) continue;
        const auto* prof = st->steam_id64 != 0 ? m_store.FindPlayer(st->steam_id64) : nullptr;
        RefreshAmbientWidgetsForSlot(slot, srvCtx, *st, prof, IsPlayerVip(slot, st->steam_id64), nowMs);
    }
}

void AdvertRuntime::RefreshAmbientWidgetsForSlot(
    int slot, const ServerTextContext& srvCtx, const PlayerSlotState& state,
    const PlayerPersistentProfile* profile, bool isVip, int64_t nowMs)
{
    RefreshBrandCornerForSlot(slot, srvCtx, state, profile, isVip);
    RefreshMetricForSlot(slot, srvCtx, state, profile, isVip, nowMs);
    RefreshKeyHintsForSlot(slot, srvCtx, state, profile, isVip, nowMs);
}

void AdvertRuntime::RefreshBrandCornerForSlot(
    int slot, const ServerTextContext& srvCtx, const PlayerSlotState& state,
    const PlayerPersistentProfile* profile, bool isVip)
{
    if (!m_hud) return;
    if (!m_config.hud.show_brand_corner || m_quietMode)
    {
        m_hud->HideSlot(slot, HudSlotKind::Card);
        return;
    }
    m_hud->ShowBrandCorner(
        slot,
        m_config.hud.brand_mode,
        m_formatter.Expand(m_config.hud.brand_title, srvCtx, &state, profile, isVip),
        m_formatter.Expand(m_config.hud.brand_meta_template, srvCtx, &state, profile, isVip),
        Tone::Accent);
}

void AdvertRuntime::RefreshMetricForSlot(
    int slot, const ServerTextContext& srvCtx, const PlayerSlotState& state,
    const PlayerPersistentProfile* profile, bool isVip, int64_t nowMs)
{
    if (!m_hud) return;
    const bool visible = m_config.hud.enable_metric_widget && !m_quietMode &&
                         RuleEngine::IsVisibilitySatisfied(m_config.hud.metric_visibility, m_phase,
                                                           static_cast<float>(m_config.budget.combat_safe_seconds),
                                                           state.is_alive, state.team, nowMs, state.last_combat_ms);
    if (!visible)
    {
        m_hud->HideSlot(slot, HudSlotKind::Stats);
        return;
    }
    std::vector<SlotHudRow> rows;
    rows.push_back(SlotHudRow{
        m_formatter.Expand(m_config.hud.metric_label, srvCtx, &state, profile, isVip),
        "",
        m_formatter.Expand(m_config.hud.metric_value_template, srvCtx, &state, profile, isVip) + " " + m_config.hud.metric_unit,
        Tone::Info, -1.0f, false});
    rows.push_back(SlotHudRow{
        "Durum",
        "",
        m_formatter.Expand(m_config.hud.metric_sub_template, srvCtx, &state, profile, isVip),
        Tone::Neutral, -1.0f, false});
    m_hud->ShowMetric(slot, m_config.hud.metric_eyebrow, rows, Tone::Info);
}

void AdvertRuntime::RefreshKeyHintsForSlot(
    int slot, const ServerTextContext& srvCtx, const PlayerSlotState& state,
    const PlayerPersistentProfile* profile, bool isVip, int64_t nowMs)
{
    if (!m_hud) return;
    const bool visible = m_config.hud.enable_keyhints_widget && !m_quietMode &&
                         !m_config.hud.keyhints_items.empty() &&
                         RuleEngine::IsVisibilitySatisfied(m_config.hud.keyhints_visibility, m_phase,
                                                           static_cast<float>(m_config.budget.combat_safe_seconds),
                                                           state.is_alive, state.team, nowMs, state.last_combat_ms);
    if (!visible)
    {
        m_hud->HideSlot(slot, HudSlotKind::Tracker);
        return;
    }
    (void)srvCtx; (void)profile; (void)isVip;
    m_hud->ShowKeyHints(slot, m_config.hud.keyhints_title, m_config.hud.keyhints_items, Tone::Info);
}

void AdvertRuntime::RenderCountdownToAll(int remainingSec, const std::string& formattedTime, Tone tone)
{
    if (!m_hud) return;
    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
    {
        if (!m_slots.GetActive(slot)) continue;
        if (m_hud->IsHudEnabledForPlayer(slot))
        {
            m_hud->ShowTimer(slot, m_countdown.Title(), formattedTime, m_countdown.Subtitle(), tone);
            if (remainingSec <= 3 && remainingSec > 0)
                m_hud->ShowCountdown(slot, std::to_string(remainingSec), 1.1f, Tone::Danger);
        }
        else if (remainingSec <= 5 || (remainingSec % 10 == 0))
        {
            m_hud->SendChat(slot, TextFormatter::FormatChat(
                "[gold]" + m_countdown.Title() + ":[default] " + formattedTime,
                m_config.general.enable_prefix, m_config.general.prefix));
        }
    }
}

void AdvertRuntime::UpdatePollTrackerForAll()
{
    if (!m_hud || !m_poll.IsActive()) return;
    const int64_t nowMs = NowMonotonicMs();
    const auto& labels = m_poll.OptionLabels();
    const auto& counts = m_poll.Counts();
    const int total = m_poll.TotalVotes();
    const int rem = m_poll.RemainingSeconds(nowMs);

    std::vector<SlotHudRow> rows;
    rows.reserve(labels.size());
    for (size_t i = 0; i < labels.size(); ++i)
    {
        const int c = i < counts.size() ? counts[i] : 0;
        const float pct = total > 0 ? static_cast<float>(c) / static_cast<float>(total) : 0.0f;
        const int pctInt = static_cast<int>(std::round(pct * 100.0f));
        rows.push_back(SlotHudRow{
            std::to_string(i + 1) + ". " + labels[i],
            "",
            std::to_string(c) + " (" + std::to_string(pctInt) + "%)",
            Tone::Accent, pct, false});
    }

    const std::string tag = std::to_string(rem) + "s";
    const std::string footer = "!" + m_config.commands.oy + " <1-" + std::to_string(labels.size()) + "> | Toplam: " + std::to_string(total);
    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
    {
        if (!m_slots.GetActive(slot)) continue;
        m_hud->ShowPollTracker(slot, m_poll.Question(), tag, rows, footer, Tone::Accent, 0.0f, nowMs);
    }
}

PollResult AdvertRuntime::FinishActivePoll(bool announce)
{
    if (m_pollTimer && g_pSource2ModScheduler)
    {
        g_pSource2ModScheduler->KillTimer(m_pollTimer);
        m_pollTimer = nullptr;
    }

    const PollResult result = m_poll.Finish(announce);
    if (m_hud)
    {
        for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
        {
            if (m_slots.GetActive(slot))
                m_hud->HidePollTracker(slot);
        }
    }

    const int64_t nowEpoch = NowUtcEpoch();
    PollHistoryEntry ph;
    ph.timestamp_epoch = nowEpoch;
    ph.question = result.question;
    ph.options = result.option_labels;
    ph.counts = result.counts;
    ph.total_votes = result.total_votes;
    ph.winner_index = result.winner_index;
    ph.winner_label = result.winner_label;
    ph.is_feedback = result.is_feedback;
    m_store.RecordPollHistory(ph);

    if (result.is_feedback)
    {
        FeedbackHistoryEntry fb;
        fb.timestamp_epoch = nowEpoch;
        fb.map_name = m_currentMap;
        fb.question = result.question;
        fb.options = result.option_labels;
        fb.counts = result.counts;
        fb.total_votes = result.total_votes;
        m_store.RecordFeedbackHistory(fb);
        if (m_external) m_external->SendDiscordFeedback(result, m_currentMap);
        if (m_eventCallbacks.on_feedback_submitted) m_eventCallbacks.on_feedback_submitted(fb);
    }
    else if (m_external)
    {
        m_external->SendDiscordPollResult(result, m_currentMap, "Poll");
    }

    if (announce && m_hud)
    {
        std::string summary;
        if (result.total_votes == 0)
            summary = "Oy kullanilmadi.";
        else if (result.is_tie)
            summary = "Berabere! (" + std::to_string(result.total_votes) + " oy)";
        else
            summary = "Kazanan: [lime]" + result.winner_label + "[default] (" + std::to_string(result.total_votes) + " oy)";
        m_hud->BroadcastChat(TextFormatter::FormatChat("[gold]" + result.eyebrow + " Bitti:[default] " + summary,
                                                       m_config.general.enable_prefix, m_config.general.prefix));
    }

    if (result.had_winner && !result.winner_command.empty() && g_pSource2ModAPI && g_pSource2ModAPI->GetEngineServer())
        g_pSource2ModAPI->GetEngineServer()->ServerCommand(result.winner_command.c_str());

    if (m_eventCallbacks.on_poll_completed)
        m_eventCallbacks.on_poll_completed(result);

    return result;
}

bool AdvertRuntime::DeliverResolvedToSlot(
    int slot,
    PlayerSlotState& state,
    const PlayerPersistentProfile* profile,
    const ResolvedDelivery& item,
    const ServerTextContext& srvCtx,
    bool isVip,
    bool isAuto,
    int cooldownSeconds,
    int64_t nowMs,
    int64_t nowUtcEpoch)
{
    if (!m_hud) return false;

    std::string exTitle = m_formatter.Expand(item.title, srvCtx, &state, profile, isVip);
    std::string exText = m_formatter.Expand(item.text, srvCtx, &state, profile, isVip);
    const std::string exChat = m_formatter.Expand(item.chat_text.empty() ? item.text : item.chat_text, srvCtx, &state, profile, isVip);
    const std::string exBadge = m_formatter.Expand(item.badge, srvCtx, &state, profile, isVip);

    if (item.coalesce_count > 1)
        exTitle += " (x" + std::to_string(item.coalesce_count) + ")";

    const float dur = item.duration_seconds > 0.0f
                          ? item.duration_seconds
                          : (item.channel == Channel::Pill ? m_config.hud.default_pill_duration_seconds
                             : item.channel == Channel::Prompt ? m_config.hud.default_prompt_duration_seconds
                                                               : m_config.hud.default_toast_duration_seconds);

    switch (item.channel)
    {
    case Channel::Toast:
        m_hud->ShowToast(slot, item.tone, exTitle, exText, dur, true);
        state.toast_timestamps_ms.push_back(nowMs);
        break;
    case Channel::ToastAndChat:
        m_hud->ShowToast(slot, item.tone, exTitle, exText, dur, false);
        m_hud->SendChat(slot, TextFormatter::FormatChat(exChat, m_config.general.enable_prefix, m_config.general.prefix));
        state.toast_timestamps_ms.push_back(nowMs);
        break;
    case Channel::Pill:
        m_hud->ShowPill(slot, item.tone, exBadge.empty() ? "INFO" : exBadge, exTitle, exText, dur, nowMs);
        state.toast_timestamps_ms.push_back(nowMs);
        break;
    case Channel::Announce:
        m_hud->ShowAnnounce(slot, item.tone, exTitle, exText, dur, false);
        state.toast_timestamps_ms.push_back(nowMs);
        break;
    case Channel::Chat:
        m_hud->SendChat(slot, TextFormatter::FormatChat(exChat, m_config.general.enable_prefix, m_config.general.prefix));
        break;
    case Channel::Prompt:
    {
        PromptUiRequest req;
        req.entry_id = item.entry_id;
        req.tone = item.tone;
        req.title = exTitle;
        req.text = exText;
        req.badge = exBadge;
        req.action_label = item.action_label.empty() ? "Ac" : item.action_label;
        req.action_command = item.action_command;
        req.dismiss_behavior = item.dismiss_behavior;
        req.snooze_hours = item.snooze_hours;
        req.duration_seconds = dur;
        req.is_auto = isAuto;

        const bool blockedByMenu = isAuto && ShouldDeferAutoMenu(m_hud->IsAnyMenuOpen(slot), true);
        if (!blockedByMenu && m_uiCallbacks.open_prompt && m_uiCallbacks.open_prompt(slot, req))
        {
            state.prompt_timestamps_ms.push_back(nowMs);
        }
        else
        {
            m_hud->ShowPromptHint(slot, "!", exTitle + ": " + exText);
            m_hud->SendChat(slot, TextFormatter::FormatChat(exChat, m_config.general.enable_prefix, m_config.general.prefix));
        }
        break;
    }
    default:
        m_hud->ShowToast(slot, item.tone, exTitle, exText, dur, true);
        break;
    }

    if (m_sound)
    {
        const std::string& snd = !item.sound_event.empty() ? item.sound_event : m_sound->DefaultSoundForChannel(item.channel);
        if (!snd.empty()) m_sound->TryPlaySound(slot, state, snd, 1.0f, 1.0f, false, nowMs);
    }

    if (!item.entry_id.empty())
    {
        state.item_session_shows[item.entry_id] += 1;
        if (cooldownSeconds > 0)
            state.item_cooldown_until_ms[item.entry_id] = nowMs + static_cast<int64_t>(cooldownSeconds) * 1000LL;
        if (state.steam_id64 != 0)
            m_store.IncrementLifetimeShow(state.steam_id64, item.entry_id);
        m_store.RecordImpression(item.entry_id, nowUtcEpoch);
        m_lastDeliveredEntryId[static_cast<size_t>(slot)] = item.entry_id;
        m_lastDeliveredEntryMs[static_cast<size_t>(slot)] = nowMs;
    }

    if (item.record_inbox)
        state.PushInbox(InboxRecord{nowUtcEpoch, item.entry_id, item.channel, item.tone, item.category, exTitle, exText, item.action_command});

    return true;
}

void AdvertRuntime::EmitPublicJoinOrLeaveNotice(
    int excludeSlot, const std::string& mode, const std::string& rawMessage,
    const PlayerSlotState& subjectSlot, const PlayerPersistentProfile* subjectProfile, bool subjectVip, Tone tone)
{
    if (!m_hud || rawMessage.empty()) return;
    const std::string m = ToLowerAscii(mode);
    if (m == "none") return;

    const ServerTextContext srvCtx = BuildServerContext();
    const std::string expanded = m_formatter.Expand(rawMessage, srvCtx, &subjectSlot, subjectProfile, subjectVip);
    const int64_t nowMs = NowMonotonicMs();

    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
    {
        if (slot == excludeSlot || !m_slots.GetActive(slot)) continue;
        if (m == "toast")
            m_hud->ShowToast(slot, tone, subjectSlot.name, expanded, 4.5f, true);
        else if (m == "pill")
            m_hud->ShowPill(slot, tone, tone == Tone::Ok ? "+" : "-", subjectSlot.name, expanded, 4.5f, nowMs, "join_leave");
        else
            m_hud->SendChat(slot, TextFormatter::FormatChat(expanded, false, {}));
    }
}

std::vector<int> AdvertRuntime::CollectMatchingSlots(TargetTeam team, int targetSlot)
{
    std::vector<int> out;
    if (targetSlot >= 0)
    {
        if (m_slots.GetActive(targetSlot))
            out.push_back(targetSlot);
        return out;
    }
    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
    {
        const auto* st = m_slots.GetActive(slot);
        if (!st) continue;
        if (MatchesTargetTeam(team, st->team))
            out.push_back(slot);
    }
    return out;
}

RuleContext AdvertRuntime::BuildRuleContext(int64_t nowMs, int64_t nowUtcEpoch) const
{
    RuleContext ctx;
    ctx.map_name = m_currentMap;
    ctx.current_round = m_currentRound;
    ctx.phase = m_phase;
    ctx.now_tick_ms = nowMs;
    ctx.now_utc_epoch = nowUtcEpoch;
    ctx.quiet_mode = m_quietMode;

    int humans = 0;
    for (int slot = 0; slot < SlotStateTable::kMaxSlots; ++slot)
        if (m_slots.GetActive(slot)) ++humans;
    ctx.human_players = humans;

    std::tm localTm{};
    GetLocalCalendar(nowUtcEpoch, ctx.local_weekday, ctx.local_minutes_of_day, localTm);
    return ctx;
}

RuleEngine::PermissionCheckFn AdvertRuntime::BuildPermissionChecker() const
{
    return [](uint64_t steamId, const std::string& perm) -> bool {
        if (perm.empty()) return true;
        if (!g_pSource2ModPermissions || steamId == 0) return false;
        return g_pSource2ModPermissions->HasPermission(steamId, perm.c_str());
    };
}

std::string AdvertRuntime::ResolvePlayerLanguage(const PlayerSlotState& state, const PlayerPersistentProfile* profile) const
{
    if (profile && !profile->language_override.empty())
        return profile->language_override;
    if (!state.language.empty())
        return state.language;
    return m_config.general.default_language;
}

std::string AdvertRuntime::ResolveLocalizedField(
    const std::string& base, const std::map<std::string, std::string>& localized, const std::string& lang) const
{
    if (!lang.empty())
    {
        auto it = localized.find(lang);
        if (it != localized.end() && !it->second.empty())
            return it->second;
    }
    return base;
}

void AdvertRuntime::RecordRecentDelivery(
    const std::string& id, Channel channel, Tone tone, const std::string& title, const std::string& text)
{
    if (m_recentDeliveries.size() >= kMaxRecentDeliveries)
        m_recentDeliveries.pop_back();
    m_recentDeliveries.push_front(DeliveryRecordSnapshot{NowUtcEpoch(), id, channel, tone, title, text});
}

void AdvertRuntime::ExecuteClientActionCommand(int slot, const std::string& command) const
{
    if (command.empty() || !g_pSource2ModClients) return;
    std::string cmd = command;
    while (!cmd.empty() && (cmd.front() == '!' || cmd.front() == '/' || cmd.front() == ' '))
        cmd.erase(cmd.begin());
    if (cmd.empty()) return;
    g_pSource2ModClients->ExecuteClientCommandFromServer(CPlayerSlot(slot), cmd.c_str());
}

int AdvertRuntime::FindEntryCooldownSeconds(const std::string& entryId) const noexcept
{
    for (const auto& entry : m_config.broadcasts.entries)
    {
        if (entry.id == entryId)
            return entry.rule.cooldown_per_player_seconds;
    }
    return 0;
}

CCSPlayerController* AdvertRuntime::ResolveEventPlayer(IGameEvent* event, const char* key)
{
    if (!event || !key) return nullptr;
    const int uid = event->GetInt(key, -1);
    if (uid < 0) return nullptr;
    return CBasePlayerController::FromUserId(uid);
}

uint64_t AdvertRuntime::ResolveSteamId(int slot, CCSPlayerController* ctrl)
{
    if (ctrl)
    {
        const uint64_t sid = ctrl->GetSteamID();
        if (sid != 0) return sid;
    }
    if (g_pSource2ModClients)
    {
        const std::string auth = g_pSource2ModClients->GetAuthId(CPlayerSlot(slot), SOURCE2MOD_AUTHID_STEAMID64, false);
        if (!auth.empty())
        {
            char* endp = nullptr;
            const unsigned long long val = std::strtoull(auth.c_str(), &endp, 10);
            if (endp && *endp == '\0') return static_cast<uint64_t>(val);
        }
    }
    return 0;
}

bool AdvertRuntime::MatchesTargetTeam(TargetTeam filter, int playerTeam) noexcept
{
    switch (filter)
    {
    case TargetTeam::All:     return true;
    case TargetTeam::Spec:    return playerTeam <= 1;
    case TargetTeam::T:       return playerTeam == 2;
    case TargetTeam::CT:      return playerTeam == 3;
    case TargetTeam::Playing: return playerTeam == 2 || playerTeam == 3;
    }
    return true;
}

} // namespace s2m_advertsystem
