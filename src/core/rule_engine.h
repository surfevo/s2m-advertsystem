#pragma once

#include "core/advert_types.h"
#include "core/config_models.h"
#include "core/player_state.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace s2m_advertsystem
{

/// Result of evaluating a broadcast/notification rule for a single player slot.
struct RuleEvaluation
{
    bool deliver_now = false;
    bool should_defer = false;
    SkipReason reason = SkipReason::None;
};

/// Non-mutating dry-run aggregation across all active player slots.
struct DryRunReport
{
    std::string item_id;
    int eligible_count = 0;
    int deferred_count = 0;
    std::map<SkipReason, int> skip_counts;

    /// Formats a human-readable summary of eligible, deferred, and per-reason skip counts.
    std::string FormatSummary() const;
};

/// Immutable server/time snapshot passed into RuleEngine evaluation methods.
struct RuleContext
{
    std::string map_name;
    int human_players = 0;
    int current_round = 0;
    MatchPhase phase = MatchPhase::LiveRound;
    int64_t now_tick_ms = 0;
    int64_t now_utc_epoch = 0;
    int local_weekday = 0;        // 0=Sunday .. 6=Saturday
    int local_minutes_of_day = 0; // 0 .. 1439
    bool quiet_mode = false;
};

/// Evaluates map wildcards, schedule windows, visibility matrix, attention budgets, and dry-runs.
class RuleEngine
{
public:
    using PermissionCheckFn = std::function<bool(uint64_t steamId64, const std::string& permission)>;

    /// Case-insensitive glob ('*', '?') map filter; '!pattern' negations override positive matches regardless of order.
    static bool MatchesMapRules(const std::vector<std::string>& patterns, std::string_view currentMap);

    /// Checks days_of_week, HH:mm local window (including midnight wrap-around), and ISO-8601 UTC date bounds.
    static bool MatchesScheduleWindow(
        const DeliveryRule& rule,
        int localWeekday,
        int localMinutesOfDay,
        int64_t nowUtcEpoch);

    /// Evaluates server-wide entry/rule filters (enabled, players, rounds, maps, schedule).
    static bool CheckGlobalConditions(
        const BroadcastEntry& entry,
        const RuleContext& ctx,
        SkipReason& outFailReason);

    /// Delegates visibility check to PlayerSlotState::IsVisibilitySatisfied without duplicating logic.
    static bool IsVisibilitySatisfied(
        Visibility visibility,
        MatchPhase phase,
        float combatSafeSec,
        bool isAlive,
        int team,
        int64_t nowMs,
        int64_t lastCombatMs);

    /// Convenience overload reading match phase, clock, alive, team, and combat timestamps from context and slot.
    static bool IsVisibilitySatisfied(
        Visibility visibility,
        const RuleContext& ctx,
        const PlayerSlotState& slot,
        float combatSafeSec);

    /// Checks rolling 60s toast/pill/announce budget and 300s prompt budget (<= 0 disables cap).
    static bool HasAttentionBudget(
        const PlayerSlotState& state,
        Channel channel,
        const BudgetConfig& budget,
        int64_t nowMs);

    /// Evaluates global + per-player filters, priority bypasses, attention budget, and visibility/deferral.
    static RuleEvaluation EvaluateForPlayer(
        const BroadcastEntry& entry,
        const RuleContext& ctx,
        const BudgetConfig& budget,
        const PlayerSlotState& slot,
        const PlayerPersistentProfile* profile = nullptr,
        const PermissionCheckFn& hasPermissionFn = {});

    /// Simulates entry evaluation across all active slots without mutating any slot or profile state.
    static DryRunReport SimulateBroadcast(
        const BroadcastEntry& entry,
        const RuleContext& ctx,
        const BudgetConfig& budget,
        const SlotStateTable& slots,
        const std::map<uint64_t, PlayerPersistentProfile>& profiles = {},
        const PermissionCheckFn& hasPermissionFn = {});

    /// Parses English weekday names ("Monday".."Sunday", "Mon".."Sun", case-insensitive) into 0=Sunday..6=Saturday.
    static bool TryParseWeekday(std::string_view name, int& outWeekday);

    /// Parses ISO-8601 UTC timestamp ("YYYY-MM-DD" or "YYYY-MM-DDTHH:MM:SSZ") into Unix epoch seconds.
    static bool TryParseIso8601Utc(std::string_view text, int64_t& outEpoch, bool isEndBound = false);
};

} // namespace s2m_advertsystem
