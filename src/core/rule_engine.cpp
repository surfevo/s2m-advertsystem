#include "core/rule_engine.h"

#include <algorithm>
#include <array>
#include <sstream>

namespace s2m_advertsystem
{
namespace
{

constexpr char AsciiLower(char ch) noexcept
{
    return (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
}

std::string_view TrimAscii(std::string_view sv) noexcept
{
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
        sv.remove_prefix(1);
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
        sv.remove_suffix(1);
    return sv;
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
    {
        if (AsciiLower(a[i]) != AsciiLower(b[i]))
            return false;
    }
    return true;
}

bool GlobMatchCaseInsensitive(std::string_view pattern, std::string_view text) noexcept
{
    size_t p = 0;
    size_t t = 0;
    size_t starIdx = std::string_view::npos;
    size_t matchIdx = 0;

    while (t < text.size())
    {
        if (p < pattern.size() && (pattern[p] == '?' || AsciiLower(pattern[p]) == AsciiLower(text[t])))
        {
            ++p;
            ++t;
        }
        else if (p < pattern.size() && pattern[p] == '*')
        {
            starIdx = p++;
            matchIdx = t;
        }
        else if (starIdx != std::string_view::npos)
        {
            p = starIdx + 1;
            t = ++matchIdx;
        }
        else
        {
            return false;
        }
    }

    while (p < pattern.size() && pattern[p] == '*')
        ++p;

    return p == pattern.size();
}

bool ParseFixedDigits(std::string_view sv, int& outVal) noexcept
{
    if (sv.empty())
        return false;
    int val = 0;
    for (char ch : sv)
    {
        if (ch < '0' || ch > '9')
            return false;
        val = val * 10 + (ch - '0');
    }
    outVal = val;
    return true;
}

bool ParseTimeMinutes(std::string_view raw, int& outMinutes) noexcept
{
    const std::string_view sv = TrimAscii(raw);
    const size_t colon = sv.find(':');
    if (colon == std::string_view::npos || colon == 0 || colon + 1 >= sv.size())
        return false;

    const std::string_view hhStr = sv.substr(0, colon);
    const std::string_view mmStr = sv.substr(colon + 1);
    if (hhStr.size() > 2 || mmStr.size() != 2)
        return false;

    int hh = 0;
    int mm = 0;
    if (!ParseFixedDigits(hhStr, hh) || !ParseFixedDigits(mmStr, mm))
        return false;
    if (hh < 0 || hh > 23 || mm < 0 || mm > 59)
        return false;

    outMinutes = hh * 60 + mm;
    return true;
}

constexpr int MaxDayInMonth(int year, int month) noexcept
{
    constexpr std::array<int, 12> kDays = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12)
        return 0;
    if (month == 2)
    {
        const bool isLeap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
        return isLeap ? 29 : 28;
    }
    return kDays[static_cast<size_t>(month - 1)];
}

constexpr int64_t DaysFromCivil(int y, unsigned m, unsigned d) noexcept
{
    y -= (m <= 2) ? 1 : 0;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153U * (m > 2U ? (m - 3U) : (m + 9U)) + 2U) / 5U + d - 1U;
    const unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
    return static_cast<int64_t>(era) * 146097LL + static_cast<int64_t>(doe) - 719468LL;
}

bool MatchesTeamFilter(const std::vector<TargetTeam>& teams, int playerTeam) noexcept
{
    if (teams.empty())
        return true;

    for (const TargetTeam target : teams)
    {
        switch (target)
        {
        case TargetTeam::All:
            return true;
        case TargetTeam::T:
            if (playerTeam == 2)
                return true;
            break;
        case TargetTeam::CT:
            if (playerTeam == 3)
                return true;
            break;
        case TargetTeam::Spec:
            if (playerTeam == 1)
                return true;
            break;
        case TargetTeam::Playing:
            if (playerTeam == 2 || playerTeam == 3)
                return true;
            break;
        }
    }
    return false;
}

int CountWithinWindow(const std::deque<int64_t>& timestampsMs, int64_t nowMs, int64_t windowMs) noexcept
{
    int count = 0;
    for (const int64_t ts : timestampsMs)
    {
        if (ts <= nowMs && (nowMs - ts) < windowMs)
            ++count;
    }
    return count;
}

} // namespace

std::string DryRunReport::FormatSummary() const
{
    std::ostringstream oss;
    oss << "DryRun[" << item_id << "]: eligible=" << eligible_count
        << ", deferred=" << deferred_count;
    if (!skip_counts.empty())
    {
        oss << ", reasons={";
        bool first = true;
        for (const auto& [reason, count] : skip_counts)
        {
            if (!first)
                oss << ", ";
            first = false;
            oss << ToString(reason) << ":" << count;
        }
        oss << "}";
    }
    return oss.str();
}

bool RuleEngine::TryParseWeekday(std::string_view name, int& outWeekday)
{
    const std::string_view sv = TrimAscii(name);
    if (sv.empty())
        return false;

    struct DayAlias
    {
        std::string_view token;
        int weekday;
    };
    static constexpr std::array<DayAlias, 17> kAliases = {{
        {"sunday", 0}, {"sun", 0},
        {"monday", 1}, {"mon", 1},
        {"tuesday", 2}, {"tue", 2}, {"tues", 2},
        {"wednesday", 3}, {"wed", 3},
        {"thursday", 4}, {"thu", 4}, {"thur", 4}, {"thurs", 4},
        {"friday", 5}, {"fri", 5},
        {"saturday", 6}, {"sat", 6}
    }};

    for (const auto& alias : kAliases)
    {
        if (EqualsIgnoreCase(sv, alias.token))
        {
            outWeekday = alias.weekday;
            return true;
        }
    }
    return false;
}

bool RuleEngine::TryParseIso8601Utc(std::string_view text, int64_t& outEpoch, bool isEndBound)
{
    const std::string_view sv = TrimAscii(text);
    if (sv.size() < 10)
        return false;
    if (sv[4] != '-' || sv[7] != '-')
        return false;

    int year = 0;
    int month = 0;
    int day = 0;
    if (!ParseFixedDigits(sv.substr(0, 4), year) ||
        !ParseFixedDigits(sv.substr(5, 2), month) ||
        !ParseFixedDigits(sv.substr(8, 2), day))
    {
        return false;
    }

    const int maxDay = MaxDayInMonth(year, month);
    if (maxDay == 0 || day < 1 || day > maxDay)
        return false;

    int hour = 0;
    int minute = 0;
    int second = 0;
    bool hasTime = false;

    if (sv.size() > 10)
    {
        const char sep = sv[10];
        if (sep != 'T' && sep != 't' && sep != ' ')
            return false;
        if (sv.size() < 19)
            return false;
        if (sv[13] != ':' || sv[16] != ':')
            return false;

        if (!ParseFixedDigits(sv.substr(11, 2), hour) ||
            !ParseFixedDigits(sv.substr(14, 2), minute) ||
            !ParseFixedDigits(sv.substr(17, 2), second))
        {
            return false;
        }
        if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59)
            return false;

        const std::string_view suffix = sv.substr(19);
        if (!suffix.empty() && suffix != "Z" && suffix != "z" && suffix != "+00:00")
            return false;

        hasTime = true;
    }

    if (!hasTime && isEndBound)
    {
        hour = 23;
        minute = 59;
        second = 59;
    }

    const int64_t days = DaysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
    outEpoch = days * 86400LL + static_cast<int64_t>(hour) * 3600LL + static_cast<int64_t>(minute) * 60LL + static_cast<int64_t>(second);
    return true;
}

bool RuleEngine::MatchesMapRules(const std::vector<std::string>& patterns, std::string_view currentMap)
{
    if (patterns.empty())
        return true;

    bool hasPositive = false;
    bool matchedPositive = false;

    for (const std::string& rawPattern : patterns)
    {
        const std::string_view pat = TrimAscii(rawPattern);
        if (pat.empty())
            continue;

        if (pat.front() == '!')
        {
            const std::string_view neg = TrimAscii(pat.substr(1));
            if (!neg.empty() && GlobMatchCaseInsensitive(neg, currentMap))
                return false;
        }
        else
        {
            hasPositive = true;
            if (!matchedPositive && GlobMatchCaseInsensitive(pat, currentMap))
                matchedPositive = true;
        }
    }

    return hasPositive ? matchedPositive : true;
}

bool RuleEngine::MatchesScheduleWindow(
    const DeliveryRule& rule,
    int localWeekday,
    int localMinutesOfDay,
    int64_t nowUtcEpoch)
{
    if (!rule.days_of_week.empty())
    {
        if (localWeekday < 0 || localWeekday > 6)
            return false;

        bool dayMatched = false;
        for (const int day : rule.days_of_week)
        {
            const int normalizedDay = (day == 7) ? 0 : day;
            if (normalizedDay == localWeekday)
            {
                dayMatched = true;
                break;
            }
        }
        if (!dayMatched)
            return false;
    }

    const bool hasStartTime = !TrimAscii(rule.time_window_start).empty();
    const bool hasEndTime = !TrimAscii(rule.time_window_end).empty();
    if (hasStartTime || hasEndTime)
    {
        if (localMinutesOfDay < 0 || localMinutesOfDay >= 1440)
            return false;

        int startMin = 0;
        int endMin = 1439;
        if (hasStartTime && !ParseTimeMinutes(rule.time_window_start, startMin))
            return false;
        if (hasEndTime && !ParseTimeMinutes(rule.time_window_end, endMin))
            return false;

        if (hasStartTime && hasEndTime)
        {
            if (startMin <= endMin)
            {
                if (localMinutesOfDay < startMin || localMinutesOfDay > endMin)
                    return false;
            }
            else
            {
                // Midnight wrap-around window (e.g., 22:00..04:00)
                if (localMinutesOfDay < startMin && localMinutesOfDay > endMin)
                    return false;
            }
        }
        else if (hasStartTime)
        {
            if (localMinutesOfDay < startMin)
                return false;
        }
        else
        {
            if (localMinutesOfDay > endMin)
                return false;
        }
    }

    const bool hasStartDate = !TrimAscii(rule.start_date_utc).empty();
    const bool hasEndDate = !TrimAscii(rule.end_date_utc).empty();
    if (hasStartDate)
    {
        int64_t startEpoch = 0;
        if (!TryParseIso8601Utc(rule.start_date_utc, startEpoch, false))
            return false;
        if (nowUtcEpoch < startEpoch)
            return false;
    }
    if (hasEndDate)
    {
        int64_t endEpoch = 0;
        if (!TryParseIso8601Utc(rule.end_date_utc, endEpoch, true))
            return false;
        if (nowUtcEpoch > endEpoch)
            return false;
    }

    return true;
}

bool RuleEngine::CheckGlobalConditions(
    const BroadcastEntry& entry,
    const RuleContext& ctx,
    SkipReason& outFailReason)
{
    if (!entry.enabled || !entry.rule.enabled)
    {
        outFailReason = SkipReason::Disabled;
        return false;
    }

    if (entry.rule.min_players > 0 && ctx.human_players < entry.rule.min_players)
    {
        outFailReason = SkipReason::PlayerCount;
        return false;
    }
    if (entry.rule.max_players > 0 && ctx.human_players > entry.rule.max_players)
    {
        outFailReason = SkipReason::PlayerCount;
        return false;
    }

    if (entry.rule.min_round > 0 && ctx.current_round < entry.rule.min_round)
    {
        outFailReason = SkipReason::RoundRange;
        return false;
    }
    if (entry.rule.max_round > 0 && ctx.current_round > entry.rule.max_round)
    {
        outFailReason = SkipReason::RoundRange;
        return false;
    }

    if (!MatchesMapRules(entry.rule.maps, ctx.map_name))
    {
        outFailReason = SkipReason::MapMismatch;
        return false;
    }

    if (!MatchesScheduleWindow(entry.rule, ctx.local_weekday, ctx.local_minutes_of_day, ctx.now_utc_epoch))
    {
        outFailReason = SkipReason::ScheduleWindow;
        return false;
    }

    outFailReason = SkipReason::None;
    return true;
}

bool RuleEngine::IsVisibilitySatisfied(
    Visibility visibility,
    MatchPhase phase,
    float combatSafeSec,
    bool isAlive,
    int team,
    int64_t nowMs,
    int64_t lastCombatMs)
{
    return PlayerSlotState::IsVisibilitySatisfied(
        visibility,
        phase,
        combatSafeSec,
        isAlive,
        team,
        nowMs,
        lastCombatMs);
}

bool RuleEngine::IsVisibilitySatisfied(
    Visibility visibility,
    const RuleContext& ctx,
    const PlayerSlotState& slot,
    float combatSafeSec)
{
    return PlayerSlotState::IsVisibilitySatisfied(
        visibility,
        ctx.phase,
        combatSafeSec,
        slot.is_alive,
        slot.team,
        ctx.now_tick_ms,
        slot.last_combat_ms);
}

bool RuleEngine::HasAttentionBudget(
    const PlayerSlotState& state,
    Channel channel,
    const BudgetConfig& budget,
    int64_t nowMs)
{
    constexpr int64_t kToastWindowMs = 60'000LL;
    constexpr int64_t kPromptWindowMs = 300'000LL;

    switch (channel)
    {
    case Channel::Toast:
    case Channel::ToastAndChat:
    case Channel::Pill:
    case Channel::Announce:
        if (budget.max_toasts_per_minute <= 0)
            return true;
        return CountWithinWindow(state.toast_timestamps_ms, nowMs, kToastWindowMs) < budget.max_toasts_per_minute;

    case Channel::Prompt:
        if (budget.max_prompts_per_5min <= 0)
            return true;
        return CountWithinWindow(state.prompt_timestamps_ms, nowMs, kPromptWindowMs) < budget.max_prompts_per_5min;

    case Channel::Chat:
    case Channel::Metric:
    case Channel::KeyHints:
    case Channel::Summary:
        return true;
    }
    return true;
}

RuleEvaluation RuleEngine::EvaluateForPlayer(
    const BroadcastEntry& entry,
    const RuleContext& ctx,
    const BudgetConfig& budget,
    const PlayerSlotState& slot,
    const PlayerPersistentProfile* profile,
    const PermissionCheckFn& hasPermissionFn)
{
    SkipReason failReason = SkipReason::None;
    if (!CheckGlobalConditions(entry, ctx, failReason))
        return RuleEvaluation{false, false, failReason};

    const bool isCritical = (entry.priority == Priority::Critical);

    if (ctx.quiet_mode && !isCritical)
        return RuleEvaluation{false, false, SkipReason::QuietMode};

    if (profile != nullptr)
    {
        if (!isCritical &&
            std::find(profile->muted_categories.begin(), profile->muted_categories.end(), entry.category) !=
                profile->muted_categories.end())
        {
            return RuleEvaluation{false, false, SkipReason::CategoryMuted};
        }

        if (!entry.id.empty())
        {
            if (std::find(profile->dismissed_ids.begin(), profile->dismissed_ids.end(), entry.id) !=
                profile->dismissed_ids.end())
            {
                return RuleEvaluation{false, false, SkipReason::Dismissed};
            }

            if (const auto snoozeIt = profile->snoozed_until_epoch.find(entry.id);
                snoozeIt != profile->snoozed_until_epoch.end() && ctx.now_utc_epoch < snoozeIt->second)
            {
                return RuleEvaluation{false, false, SkipReason::Snoozed};
            }
        }
    }

    if (!MatchesTeamFilter(entry.rule.teams, slot.team))
        return RuleEvaluation{false, false, SkipReason::TeamMismatch};

    if (!entry.rule.require_permission.empty())
    {
        if (!hasPermissionFn || !hasPermissionFn(slot.steam_id64, entry.rule.require_permission))
            return RuleEvaluation{false, false, SkipReason::PermissionDenied};
    }

    if (!entry.rule.exclude_permission.empty())
    {
        if (hasPermissionFn && hasPermissionFn(slot.steam_id64, entry.rule.exclude_permission))
            return RuleEvaluation{false, false, SkipReason::PermissionDenied};
    }

    if (entry.rule.min_playtime_minutes > 0 || entry.rule.max_playtime_minutes > 0)
    {
        const int persistedMinutes = profile ? profile->total_playtime_minutes : 0;
        const int sessionMinutes = (slot.connected_at_epoch > 0 && ctx.now_utc_epoch > slot.connected_at_epoch)
            ? static_cast<int>((ctx.now_utc_epoch - slot.connected_at_epoch) / 60LL)
            : 0;
        const int totalMinutes = persistedMinutes + sessionMinutes;

        if (entry.rule.min_playtime_minutes > 0 && totalMinutes < entry.rule.min_playtime_minutes)
            return RuleEvaluation{false, false, SkipReason::PlaytimeRange};
        if (entry.rule.max_playtime_minutes > 0 && totalMinutes > entry.rule.max_playtime_minutes)
            return RuleEvaluation{false, false, SkipReason::PlaytimeRange};
    }

    if (entry.rule.cooldown_per_player_seconds > 0 && !entry.id.empty())
    {
        if (const auto cdIt = slot.item_cooldown_until_ms.find(entry.id);
            cdIt != slot.item_cooldown_until_ms.end() && ctx.now_tick_ms < cdIt->second)
        {
            return RuleEvaluation{false, false, SkipReason::Cooldown};
        }
    }

    if (entry.rule.max_shows_per_session > 0 && !entry.id.empty())
    {
        if (const auto sessIt = slot.item_session_shows.find(entry.id);
            sessIt != slot.item_session_shows.end() && sessIt->second >= entry.rule.max_shows_per_session)
        {
            return RuleEvaluation{false, false, SkipReason::SessionCap};
        }
    }

    if (entry.rule.max_shows_lifetime > 0 && profile != nullptr && !entry.id.empty())
    {
        if (const auto lifeIt = profile->lifetime_shows.find(entry.id);
            lifeIt != profile->lifetime_shows.end() && lifeIt->second >= entry.rule.max_shows_lifetime)
        {
            return RuleEvaluation{false, false, SkipReason::LifetimeCap};
        }
    }

    if (!isCritical && !HasAttentionBudget(slot, entry.channel, budget, ctx.now_tick_ms))
        return RuleEvaluation{false, false, SkipReason::BudgetExceeded};

    const float combatSafeSec = static_cast<float>(budget.combat_safe_seconds);
    if (!IsVisibilitySatisfied(entry.rule.visibility, ctx, slot, combatSafeSec))
    {
        if (entry.rule.defer_if_blocked)
            return RuleEvaluation{false, true, SkipReason::Deferred};
        return RuleEvaluation{false, false, SkipReason::VisibilityBlocked};
    }

    return RuleEvaluation{true, false, SkipReason::None};
}

DryRunReport RuleEngine::SimulateBroadcast(
    const BroadcastEntry& entry,
    const RuleContext& ctx,
    const BudgetConfig& budget,
    const SlotStateTable& slots,
    const std::map<uint64_t, PlayerPersistentProfile>& profiles,
    const PermissionCheckFn& hasPermissionFn)
{
    DryRunReport report;
    report.item_id = entry.id;

    for (const PlayerSlotState& slot : slots.Slots())
    {
        if (!slot.active)
            continue;

        const PlayerPersistentProfile* profile = nullptr;
        if (slot.steam_id64 != 0)
        {
            if (const auto it = profiles.find(slot.steam_id64); it != profiles.end())
                profile = &it->second;
        }

        const RuleEvaluation eval = EvaluateForPlayer(entry, ctx, budget, slot, profile, hasPermissionFn);
        if (eval.deliver_now)
        {
            ++report.eligible_count;
        }
        else if (eval.should_defer)
        {
            ++report.deferred_count;
            ++report.skip_counts[eval.reason];
        }
        else
        {
            ++report.skip_counts[eval.reason];
        }
    }

    return report;
}

} // namespace s2m_advertsystem
