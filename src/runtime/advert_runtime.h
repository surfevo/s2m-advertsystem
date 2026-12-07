#pragma once

#include "core/advert_types.h"
#include "core/config_models.h"
#include "core/interactive_engine.h"
#include "core/player_state.h"
#include "core/rule_engine.h"
#include "core/slot_arbitrator.h"
#include "core/text_formatter.h"
#include "storage/persistent_store.h"

#include <source2mod/ISource2ModTypes.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <random>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class Timer;
class IGameEvent;
class CCSPlayerController;

namespace s2m_advertsystem
{

class HudBridge;
class SoundService;
class ExternalService;

/// Payload handed to AdvertMenus when opening an interactive CTA prompt menu.
struct PromptUiRequest
{
    std::string entry_id;
    Tone tone = Tone::Accent;
    std::string title;
    std::string text;
    std::string badge;
    std::string action_label;
    std::string action_command;
    DismissBehavior dismiss_behavior = DismissBehavior::Once;
    int snooze_hours = 24;
    float duration_seconds = 12.0f;
    bool is_auto = false;
};

/// Payload handed to AdvertMenus when opening a live poll or feedback vote menu.
struct PollUiRequest
{
    std::string eyebrow;
    std::string question;
    std::vector<std::string> options;
    int duration_seconds = 30;
    bool is_feedback = false;
    bool use_mouse = false;
    bool is_auto = false;
};

/// Decoupled UI callbacks registered by AdvertMenus so runtime/ has no circular dependency on ui/.
struct InteractiveUiCallbacks
{
    using PromptUiFn = std::function<bool(int slot, const PromptUiRequest& req)>;
    using PollUiFn = std::function<bool(int slot, const PollUiRequest& req)>;
    using MotdUiFn = std::function<bool(int slot, bool isAuto)>;
    using QuickGridUiFn = std::function<bool(int slot, const std::string& titleOverride, const std::vector<QuickGridTile>& tilesOverride)>;

    PromptUiFn open_prompt;
    PollUiFn open_poll;
    MotdUiFn open_motd;
    QuickGridUiFn open_quickgrid;
};

/// Event hooks forwarded by the plugin layer to IAdvertSystemListener subscribers.
struct RuntimeListenerCallbacks
{
    using PromptRespondedFn = std::function<void(int slot, uint64_t steamId, const std::string& entryId, bool accepted)>;
    using PollCompletedFn = std::function<void(const PollResult& result)>;
    using FeedbackSubmittedFn = std::function<void(const FeedbackHistoryEntry& entry)>;

    PromptRespondedFn on_prompt_responded;
    PollCompletedFn on_poll_completed;
    FeedbackSubmittedFn on_feedback_submitted;
};

/// Main-thread orchestrator for scheduled broadcasts, timers, CombatSafe tracking,
/// welcome/changelog briefings, ambient widgets, live polls, countdowns, and RCON pushes.
class AdvertRuntime
{
public:
    static constexpr size_t kMaxRecentDeliveries = 15;

    AdvertRuntime();
    ~AdvertRuntime();

    AdvertRuntime(const AdvertRuntime&) = delete;
    AdvertRuntime& operator=(const AdvertRuntime&) = delete;
    AdvertRuntime(AdvertRuntime&&) = delete;
    AdvertRuntime& operator=(AdvertRuntime&&) = delete;

    /// Binds service dependencies, loads or initializes config.json, and loads PersistentStore.
    bool Initialize(
        HudBridge* hud,
        SoundService* sound,
        ExternalService* external,
        const std::string& configPath = {},
        const std::string& dataDir = {});

    /// Registers repeating scheduler timers, game event hooks, and optional late-load player sync.
    bool Load(bool late);

    /// Stops all timers, unhooks game events/GameFrame, flushes dirty persistence, and clears slots.
    void Unload();

    /// Re-reads config.json from disk, preserving prior config on parse error; updates timers if loaded.
    bool ReloadConfig(std::string* outError = nullptr, std::vector<std::string>* outWarnings = nullptr);

    /// Resets per-map timers/phase state and marks map start timestamp for mp_timelimit tracking.
    void OnMapStart(const std::string& mapName);

    /// Stops transient interactive polls/countdowns and flushes PersistentStore at map change.
    void OnMapEnd();

    /// Populates slot state, detects cl_language, marks session start, and handles public join notice.
    void OnClientPutInServer(int slot, bool lateSync = false);

    /// Updates SteamID64 if Steam auth finished after OnClientPutInServer.
    void OnClientAuthorized(int slot, uint64_t steamId);

    /// Accrues session playtime, emits public leave notice, and clears slot/HUD state.
    void OnClientDisconnect(int slot);

    /// Registers UI callbacks implemented by AdvertMenus.
    void SetInteractiveUiCallbacks(InteractiveUiCallbacks callbacks);
    void SetPromptUiCallback(InteractiveUiCallbacks::PromptUiFn cb);
    void SetPollUiCallback(InteractiveUiCallbacks::PollUiFn cb);
    void SetMotdUiCallback(InteractiveUiCallbacks::MotdUiFn cb);
    void SetQuickGridUiCallback(InteractiveUiCallbacks::QuickGridUiFn cb);

    /// Registers public-API listener callbacks.
    void SetListenerCallbacks(RuntimeListenerCallbacks callbacks);
    void SetOnPromptResponded(RuntimeListenerCallbacks::PromptRespondedFn cb);
    void SetOnPollCompleted(RuntimeListenerCallbacks::PollCompletedFn cb);
    void SetOnFeedbackSubmitted(RuntimeListenerCallbacks::FeedbackSubmittedFn cb);

    /// Advances scheduled rotation (sequential or weighted_random) and delivers to eligible players.
    bool BroadcastNextScheduled(bool force = false);

    /// Evaluates RuleEngine and delivers (or defers) a BroadcastEntry to a single slot.
    bool SendEntryToPlayer(int slot, const BroadcastEntry& entry, bool isAuto = false);

    /// Finds a configured BroadcastEntry by id and sends it to slot.
    bool SendEntryToPlayer(int slot, const std::string& entryId, bool isAuto = false);

    /// Triggers an immediate toast (with chat fallback) to a slot or matching team.
    bool TriggerToast(
        const std::string& title,
        const std::string& text,
        Tone tone = Tone::Info,
        float durationSec = 0.0f,
        TargetTeam team = TargetTeam::All,
        int targetSlot = -1,
        const std::string& soundEvent = {},
        bool sendChatToo = false);

    /// Triggers a transient HUD card pill (with chat fallback) to a slot or matching team.
    bool TriggerPill(
        const std::string& badge,
        const std::string& title,
        const std::string& body,
        Tone tone = Tone::Info,
        float durationSec = 0.0f,
        TargetTeam team = TargetTeam::All,
        int targetSlot = -1,
        const std::string& ownerKey = "pill");

    /// Triggers a top announcement banner (or reveal) to a slot or matching team.
    bool TriggerAnnounce(
        const std::string& title,
        const std::string& subtitle,
        Tone tone = Tone::Gold,
        float durationSec = 0.0f,
        TargetTeam team = TargetTeam::All,
        int targetSlot = -1,
        bool useReveal = false);

    /// Triggers an interactive CTA prompt to a slot or matching team, respecting RF-4 open-menu guards.
    bool TriggerPrompt(
        const BroadcastEntry& entry,
        TargetTeam team = TargetTeam::All,
        int targetSlot = -1,
        bool isAuto = false);

    /// Convenience overload constructing a Prompt entry from explicit parameters.
    bool TriggerPrompt(
        const std::string& entryId,
        const std::string& title,
        const std::string& text,
        const std::string& actionLabel,
        const std::string& actionCommand,
        Tone tone = Tone::Accent,
        DismissBehavior dismissBehavior = DismissBehavior::Once,
        int snoozeHours = 24,
        TargetTeam team = TargetTeam::All,
        int targetSlot = -1,
        bool isAuto = false);

    /// Records a player's prompt response (click/snooze/dismiss), runs CTA command if accepted, and notifies listeners.
    void HandlePromptResponse(
        int slot,
        const std::string& entryId,
        bool accepted,
        const std::string& actionCommand = {},
        DismissBehavior dismissBehavior = DismissBehavior::Once,
        int snoozeHours = 24,
        bool isSnooze = false);

    /// Starts a server-wide 5 Hz countdown (!gerisayim).
    bool StartCountdown(
        int seconds,
        const std::string& title,
        const std::string& subtitle = {},
        const std::string& startedBy = "Admin",
        Tone tone = Tone::Warn);

    /// Stops any active countdown and clears countdown/timer HUD widgets.
    bool StopCountdown(bool announce = true);

    /// Starts a server-wide 1 Hz live poll (!anket).
    bool StartPoll(const PollRequest& request, bool isAuto = false);

    /// Stops any active poll early, returning tallied PollResult.
    PollResult StopPoll(bool announce = true);

    /// Records or updates a player's 1-based vote in the active poll/feedback survey.
    PollVoteOutcome CastVote(int slot, int option1Based);

    /// Starts a Map Pulse feedback survey (!nabiz) from FeedbackConfig.
    bool StartQuickFeedback(bool isAuto = false);

    /// Plays a named AudioClipConfig to matching players.
    bool PlayAudioClip(
        const std::string& clipId,
        TargetTeam team = TargetTeam::All,
        int targetSlot = -1);

    /// Triggers a configured QuickPreset by id.
    bool TriggerPreset(const std::string& presetId);

    /// Toggles global quiet mode and refreshes ambient HUD widgets immediately.
    void SetQuietMode(bool enabled);

    /// Refreshes the configured ambient Metric widget for targetSlot (or all active slots if < 0).
    void ShowMetric(int targetSlot = -1);

    /// Renders a custom Metric payload on matching players' Stats slot.
    void ShowMetric(
        const std::string& title,
        const std::vector<SlotHudRow>& rows,
        Tone tone = Tone::Info,
        float bar = -1.0f,
        const std::string& footLeftLabel = {},
        const std::string& footLeftValue = {},
        const std::string& footRightLabel = {},
        const std::string& footRightValue = {},
        TargetTeam team = TargetTeam::All,
        int targetSlot = -1);

    /// Refreshes the configured ambient KeyHints widget for targetSlot (or all active slots if < 0).
    void ShowKeyHints(int targetSlot = -1);

    /// Renders a custom KeyHints payload on matching players' Tracker slot.
    void ShowKeyHints(
        const std::string& title,
        const std::vector<KeyHintItem>& items,
        Tone tone = Tone::Info,
        const std::string& tag = {},
        const std::string& footer = {},
        TargetTeam team = TargetTeam::All,
        int targetSlot = -1);

    /// Renders a transient Summary panel on matching players' Stats slot.
    void ShowSummary(
        const std::string& title,
        const std::vector<SlotHudRow>& rows,
        Tone tone = Tone::Info,
        float sec = 8.0f,
        float bar = -1.0f,
        const std::string& footLeftLabel = {},
        const std::string& footLeftValue = {},
        const std::string& footRightLabel = {},
        const std::string& footRightValue = {},
        TargetTeam team = TargetTeam::All,
        int targetSlot = -1);

    /// Executes any of the 14 s2m_advert_push actions on the game thread.
    bool ExecutePushPayload(const PushPayload& payload, std::string& outMessage);

    /// Player preference & inbox helpers for menus/commands.
    void SetPlayerHudEnabled(int slot, bool enabled);
    bool TogglePlayerCategoryMute(int slot, Category cat);
    void SetPlayerSoundsMuted(int slot, bool muted);
    void SetPlayerLanguage(int slot, const std::string& lang);
    void MarkChangelogSeen(int slot);
    std::vector<InboxRecord> GetPlayerInbox(int slot) const;

    /// Builds a live operational snapshot for state.json and status APIs.
    LiveStateSnapshot BuildStateSnapshot() const;

    /// Non-mutating dry-run simulation for an entry by id/1-based index or value.
    bool SimulateEntry(const std::string& entryIdOrIndex, DryRunReport& outReport) const;
    DryRunReport SimulateEntry(const BroadcastEntry& entry) const;

    /// Builds a multi-line diagnostics summary covering HUD, timers, queues, and storage.
    std::string BuildDiagnosticsReport() const;

    /// Returns up to 15 recent server deliveries, or replays a specific history index.
    std::vector<DeliveryRecordSnapshot> ReplayHistory() const;
    bool ReplayHistoryItem(size_t index, TargetTeam team = TargetTeam::All, int targetSlot = -1);

    /// Core subsystem accessors.
    SlotStateTable& Slots() noexcept { return m_slots; }
    const SlotStateTable& Slots() const noexcept { return m_slots; }

    TextFormatter& Formatter() noexcept { return m_formatter; }
    const TextFormatter& Formatter() const noexcept { return m_formatter; }

    PersistentStore& Store() noexcept { return m_store; }
    const PersistentStore& Store() const noexcept { return m_store; }

    AdvertConfig& Config() noexcept { return m_config; }
    const AdvertConfig& Config() const noexcept { return m_config; }

    HudBridge* Hud() const noexcept { return m_hud; }
    SoundService* Sound() const noexcept { return m_sound; }
    ExternalService* External() const noexcept { return m_external; }

    const PollState& Poll() const noexcept { return m_poll; }
    const CountdownState& Countdown() const noexcept { return m_countdown; }

    bool IsLoaded() const noexcept { return m_loaded; }
    bool IsQuietMode() const noexcept { return m_quietMode; }
    MatchPhase Phase() const noexcept { return m_phase; }
    const std::string& CurrentMap() const noexcept { return m_currentMap; }
    int CurrentRound() const noexcept { return m_currentRound; }
    const std::string& ConfigPath() const noexcept { return m_configPath; }

    bool HasPermission(int slot, const std::string& permission) const;
    bool HasAdminPermission(int slot) const;
    bool IsPlayerVip(int slot, uint64_t steamId = 0) const;

    ServerTextContext BuildServerContext() const;
    std::string ExpandForSlot(std::string_view tpl, int slot) const;

private:
    struct ResolvedDelivery
    {
        std::string entry_id;
        Channel channel = Channel::Toast;
        Tone tone = Tone::Info;
        Category category = Category::Ad;
        Priority priority = Priority::Normal;
        std::string title;
        std::string text;
        std::string chat_text;
        std::string badge;
        std::string action_label;
        std::string action_command;
        DismissBehavior dismiss_behavior = DismissBehavior::Once;
        int snooze_hours = 24;
        std::string sound_event;
        float duration_seconds = 0.0f;
        bool record_inbox = true;
        int coalesce_count = 1;
    };

    void StartRepeatingTimers();
    void StopRepeatingTimers();
    void StopAllTimers();
    void HookGameEvents();
    void UnhookGameEvents();

    void ProcessRotationTick();
    void ProcessWelcomeTick();
    void ProcessDeferredSweepTick();
    void ProcessTickerTick();
    void ProcessMapEndCheckTick();
    void ProcessSnapshotFlushTick();
    void ProcessAmbientRefreshTick();
    void ProcessCountdownTick();
    void ProcessPollTick();

    void SyncAllSlotsFromEngine();
    void SyncSlotFromController(int slot);
    void FlushDeferredForSlot(int slot, int64_t nowMs, int64_t nowUtcEpoch);

    void RefreshAllAmbientWidgets();
    void RefreshAmbientWidgetsForSlot(
        int slot,
        const ServerTextContext& srvCtx,
        const PlayerSlotState& state,
        const PlayerPersistentProfile* profile,
        bool isVip,
        int64_t nowMs);
    void RefreshBrandCornerForSlot(
        int slot,
        const ServerTextContext& srvCtx,
        const PlayerSlotState& state,
        const PlayerPersistentProfile* profile,
        bool isVip);
    void RefreshMetricForSlot(
        int slot,
        const ServerTextContext& srvCtx,
        const PlayerSlotState& state,
        const PlayerPersistentProfile* profile,
        bool isVip,
        int64_t nowMs);
    void RefreshKeyHintsForSlot(
        int slot,
        const ServerTextContext& srvCtx,
        const PlayerSlotState& state,
        const PlayerPersistentProfile* profile,
        bool isVip,
        int64_t nowMs);

    void RenderCountdownToAll(int remainingSec, const std::string& formattedTime, Tone tone);
    void UpdatePollTrackerForAll();
    PollResult FinishActivePoll(bool announce);

    bool DeliverResolvedToSlot(
        int slot,
        PlayerSlotState& state,
        const PlayerPersistentProfile* profile,
        const ResolvedDelivery& item,
        const ServerTextContext& srvCtx,
        bool isVip,
        bool isAuto,
        int cooldownSeconds,
        int64_t nowMs,
        int64_t nowUtcEpoch);

    void EmitPublicJoinOrLeaveNotice(
        int excludeSlot,
        const std::string& mode,
        const std::string& rawMessage,
        const PlayerSlotState& subjectSlot,
        const PlayerPersistentProfile* subjectProfile,
        bool subjectVip,
        Tone tone);

    std::vector<int> CollectMatchingSlots(TargetTeam team, int targetSlot);
    RuleContext BuildRuleContext(int64_t nowMs, int64_t nowUtcEpoch) const;
    RuleEngine::PermissionCheckFn BuildPermissionChecker() const;

    std::string ResolvePlayerLanguage(const PlayerSlotState& state, const PlayerPersistentProfile* profile) const;
    std::string ResolveLocalizedField(
        const std::string& base,
        const std::map<std::string, std::string>& localized,
        const std::string& lang) const;

    void RecordRecentDelivery(
        const std::string& id,
        Channel channel,
        Tone tone,
        const std::string& title,
        const std::string& text);

    void ExecuteClientActionCommand(int slot, const std::string& command) const;
    int FindEntryCooldownSeconds(const std::string& entryId) const noexcept;

    static CCSPlayerController* ResolveEventPlayer(IGameEvent* event, const char* key);
    static uint64_t ResolveSteamId(int slot, CCSPlayerController* ctrl);
    static bool MatchesTargetTeam(TargetTeam filter, int playerTeam) noexcept;

    HudBridge* m_hud = nullptr;
    SoundService* m_sound = nullptr;
    ExternalService* m_external = nullptr;

    std::string m_configPath;
    std::string m_dataDir;

    AdvertConfig m_config;
    SlotStateTable m_slots;
    TextFormatter m_formatter;
    PersistentStore m_store;
    PollState m_poll;
    CountdownState m_countdown;

    InteractiveUiCallbacks m_uiCallbacks;
    RuntimeListenerCallbacks m_eventCallbacks;

    bool m_initialized = false;
    bool m_loaded = false;
    bool m_quietMode = false;

    std::string m_currentMap;
    MatchPhase m_phase = MatchPhase::LiveRound;
    int m_currentRound = 0;
    int64_t m_mapStartTimeMs = 0;
    int64_t m_firstBroadcastTimeMs = 0;
    bool m_autoFeedbackTriggered = false;
    bool m_mapEndNoticeSent = false;

    size_t m_rotationCursor = 0;
    size_t m_tickerCursor = 0;
    std::string m_lastRandomEntryId;
    std::mt19937 m_rng;

    std::deque<DeliveryRecordSnapshot> m_recentDeliveries;
    std::array<bool, SlotStateTable::kMaxSlots> m_changelogNotified{};
    std::array<std::string, SlotStateTable::kMaxSlots> m_lastDeliveredEntryId{};
    std::array<int64_t, SlotStateTable::kMaxSlots> m_lastDeliveredEntryMs{};
    std::unordered_map<uint64_t, int64_t> m_lastJoinNoticeEpoch;
    std::unordered_map<uint64_t, int64_t> m_lastLeaveNoticeEpoch;

    std::vector<Source2ModHookId> m_eventHooks;
    Source2ModHookId m_gameFrameHook = 0;

    Timer* m_rotationTimer = nullptr;
    Timer* m_welcomeTimer = nullptr;
    Timer* m_deferredTimer = nullptr;
    Timer* m_tickerTimer = nullptr;
    Timer* m_mapEndTimer = nullptr;
    Timer* m_snapshotTimer = nullptr;
    Timer* m_ambientTimer = nullptr;
    Timer* m_countdownTimer = nullptr;
    Timer* m_pollTimer = nullptr;
};

} // namespace s2m_advertsystem
