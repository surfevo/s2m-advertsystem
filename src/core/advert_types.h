#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace s2m_advertsystem
{

/// Visual and semantic tone for HUD cards, toasts, and chat formatting.
enum class Tone : uint8_t
{
    Neutral = 0,
    Info,
    Ok,
    Warn,
    Danger,
    Accent,
    Gold
};

/// Delivery priority; Critical bypasses quiet mode, category opt-outs, and attention budgets.
enum class Priority : int
{
    Low = 0,
    Normal = 10,
    High = 20,
    Urgent = 30,
    Critical = 40
};

/// Logical notification category used for per-player muting and analytics.
enum class Category : uint8_t
{
    Ad = 0,
    Info,
    Tip,
    Event,
    Announcement,
    Social,
    System
};

/// Team target filter for broadcasts and push payloads.
enum class TargetTeam : uint8_t
{
    All = 0,
    T,
    CT,
    Spec,
    Playing
};

/// Visibility rule determining when a delivery is allowed vs deferred/skipped.
enum class Visibility : uint8_t
{
    Always = 0,
    Warmup,
    FreezeTime,
    LiveRound,
    RoundEnd,
    DeadOrSpec,
    CombatSafe,
    AliveOnly
};

/// Presentation channel for a notification or ambient widget.
enum class Channel : uint8_t
{
    Toast = 0,
    Pill,
    Chat,
    ToastAndChat,
    Prompt,
    Announce,
    Metric,
    KeyHints,
    Summary
};

/// How player dismissal affects future deliveries of an interactive prompt/entry.
enum class DismissBehavior : uint8_t
{
    Once = 0,
    Snooze,
    DismissForever
};

/// Current CS2 match phase tracked from game events.
enum class MatchPhase : uint8_t
{
    Warmup = 0,
    FreezeTime,
    LiveRound,
    RoundEnd
};

/// Outcome reason when RuleEngine evaluates an entry for a player slot.
enum class SkipReason : uint8_t
{
    None = 0,
    Disabled,
    PlayerCount,
    RoundRange,
    MapMismatch,
    ScheduleWindow,
    QuietMode,
    CategoryMuted,
    Dismissed,
    Snoozed,
    TeamMismatch,
    PermissionDenied,
    PlaytimeRange,
    Cooldown,
    SessionCap,
    LifetimeCap,
    BudgetExceeded,
    VisibilityBlocked,
    Deferred
};

/// Single-instance CustomhudManager_s2m slots arbitrated by SlotArbitrator.
enum class HudSlotKind : uint8_t
{
    Card = 0,
    Stats,
    Tracker
};

namespace detail
{

/// Normalizes an enum token to lowercase ASCII, stripping '_', '-', and whitespace.
inline std::string NormalizeEnumToken(std::string_view input)
{
    std::string out;
    out.reserve(input.size());
    for (unsigned char ch : input)
    {
        if (ch == '_' || ch == '-' || ch == ' ' || ch == '\t')
            continue;
        if (ch >= 'A' && ch <= 'Z')
            out.push_back(static_cast<char>(ch - 'A' + 'a'));
        else
            out.push_back(static_cast<char>(ch));
    }
    return out;
}

template <typename EnumT>
struct EnumEntry
{
    std::string_view canonical;
    std::string_view normalized;
    EnumT value;
};

template <typename EnumT, size_t N>
inline std::string_view LookupToString(EnumT value, const std::array<EnumEntry<EnumT>, N>& table, std::string_view fallback)
{
    for (const auto& entry : table)
    {
        if (entry.value == value && !entry.canonical.empty())
            return entry.canonical;
    }
    return fallback;
}

template <typename EnumT, size_t N>
inline bool LookupTryParse(std::string_view input, const std::array<EnumEntry<EnumT>, N>& table, EnumT& out)
{
    const std::string norm = NormalizeEnumToken(input);
    if (norm.empty())
        return false;
    for (const auto& entry : table)
    {
        if (norm == entry.normalized)
        {
            out = entry.value;
            return true;
        }
    }
    return false;
}

inline constexpr std::array<EnumEntry<Tone>, 10> kToneTable = {{
    {"Neutral", "neutral", Tone::Neutral},
    {"Info", "info", Tone::Info},
    {"Ok", "ok", Tone::Ok},
    {"", "success", Tone::Ok},
    {"Warn", "warn", Tone::Warn},
    {"", "warning", Tone::Warn},
    {"Danger", "danger", Tone::Danger},
    {"", "error", Tone::Danger},
    {"Accent", "accent", Tone::Accent},
    {"Gold", "gold", Tone::Gold},
}};

inline constexpr std::array<EnumEntry<Priority>, 5> kPriorityTable = {{
    {"Low", "low", Priority::Low},
    {"Normal", "normal", Priority::Normal},
    {"High", "high", Priority::High},
    {"Urgent", "urgent", Priority::Urgent},
    {"Critical", "critical", Priority::Critical},
}};

inline constexpr std::array<EnumEntry<Category>, 7> kCategoryTable = {{
    {"Ad", "ad", Category::Ad},
    {"Info", "info", Category::Info},
    {"Tip", "tip", Category::Tip},
    {"Event", "event", Category::Event},
    {"Announcement", "announcement", Category::Announcement},
    {"Social", "social", Category::Social},
    {"System", "system", Category::System},
}};

inline constexpr std::array<EnumEntry<TargetTeam>, 8> kTargetTeamTable = {{
    {"All", "all", TargetTeam::All},
    {"T", "t", TargetTeam::T},
    {"", "terrorist", TargetTeam::T},
    {"CT", "ct", TargetTeam::CT},
    {"", "counterterrorist", TargetTeam::CT},
    {"Spec", "spec", TargetTeam::Spec},
    {"", "spectator", TargetTeam::Spec},
    {"Playing", "playing", TargetTeam::Playing},
}};

inline constexpr std::array<EnumEntry<Visibility>, 8> kVisibilityTable = {{
    {"Always", "always", Visibility::Always},
    {"Warmup", "warmup", Visibility::Warmup},
    {"FreezeTime", "freezetime", Visibility::FreezeTime},
    {"LiveRound", "liveround", Visibility::LiveRound},
    {"RoundEnd", "roundend", Visibility::RoundEnd},
    {"DeadOrSpec", "deadorspec", Visibility::DeadOrSpec},
    {"CombatSafe", "combatsafe", Visibility::CombatSafe},
    {"AliveOnly", "aliveonly", Visibility::AliveOnly},
}};

inline constexpr std::array<EnumEntry<Channel>, 10> kChannelTable = {{
    {"Toast", "toast", Channel::Toast},
    {"Pill", "pill", Channel::Pill},
    {"Chat", "chat", Channel::Chat},
    {"ToastAndChat", "toastandchat", Channel::ToastAndChat},
    {"", "toast+chat", Channel::ToastAndChat},
    {"Prompt", "prompt", Channel::Prompt},
    {"Announce", "announce", Channel::Announce},
    {"Metric", "metric", Channel::Metric},
    {"KeyHints", "keyhints", Channel::KeyHints},
    {"Summary", "summary", Channel::Summary},
}};

inline constexpr std::array<EnumEntry<DismissBehavior>, 3> kDismissBehaviorTable = {{
    {"Once", "once", DismissBehavior::Once},
    {"Snooze", "snooze", DismissBehavior::Snooze},
    {"DismissForever", "dismissforever", DismissBehavior::DismissForever},
}};

inline constexpr std::array<EnumEntry<MatchPhase>, 4> kMatchPhaseTable = {{
    {"Warmup", "warmup", MatchPhase::Warmup},
    {"FreezeTime", "freezetime", MatchPhase::FreezeTime},
    {"LiveRound", "liveround", MatchPhase::LiveRound},
    {"RoundEnd", "roundend", MatchPhase::RoundEnd},
}};

inline constexpr std::array<EnumEntry<SkipReason>, 19> kSkipReasonTable = {{
    {"None", "none", SkipReason::None},
    {"Disabled", "disabled", SkipReason::Disabled},
    {"PlayerCount", "playercount", SkipReason::PlayerCount},
    {"RoundRange", "roundrange", SkipReason::RoundRange},
    {"MapMismatch", "mapmismatch", SkipReason::MapMismatch},
    {"ScheduleWindow", "schedulewindow", SkipReason::ScheduleWindow},
    {"QuietMode", "quietmode", SkipReason::QuietMode},
    {"CategoryMuted", "categorymuted", SkipReason::CategoryMuted},
    {"Dismissed", "dismissed", SkipReason::Dismissed},
    {"Snoozed", "snoozed", SkipReason::Snoozed},
    {"TeamMismatch", "teammismatch", SkipReason::TeamMismatch},
    {"PermissionDenied", "permissiondenied", SkipReason::PermissionDenied},
    {"PlaytimeRange", "playtimerange", SkipReason::PlaytimeRange},
    {"Cooldown", "cooldown", SkipReason::Cooldown},
    {"SessionCap", "sessioncap", SkipReason::SessionCap},
    {"LifetimeCap", "lifetimecap", SkipReason::LifetimeCap},
    {"BudgetExceeded", "budgetexceeded", SkipReason::BudgetExceeded},
    {"VisibilityBlocked", "visibilityblocked", SkipReason::VisibilityBlocked},
    {"Deferred", "deferred", SkipReason::Deferred},
}};

inline constexpr std::array<EnumEntry<HudSlotKind>, 3> kHudSlotKindTable = {{
    {"Card", "card", HudSlotKind::Card},
    {"Stats", "stats", HudSlotKind::Stats},
    {"Tracker", "tracker", HudSlotKind::Tracker},
}};

} // namespace detail

inline std::string_view ToString(Tone v) { return detail::LookupToString(v, detail::kToneTable, "Neutral"); }
inline bool TryParseTone(std::string_view s, Tone& out) { return detail::LookupTryParse(s, detail::kToneTable, out); }
inline Tone ParseTone(std::string_view s, Tone def = Tone::Neutral) { Tone v = def; TryParseTone(s, v); return v; }

inline std::string_view ToString(Priority v) { return detail::LookupToString(v, detail::kPriorityTable, "Normal"); }
inline bool TryParsePriority(std::string_view s, Priority& out) { return detail::LookupTryParse(s, detail::kPriorityTable, out); }
inline Priority ParsePriority(std::string_view s, Priority def = Priority::Normal) { Priority v = def; TryParsePriority(s, v); return v; }

inline std::string_view ToString(Category v) { return detail::LookupToString(v, detail::kCategoryTable, "Info"); }
inline bool TryParseCategory(std::string_view s, Category& out) { return detail::LookupTryParse(s, detail::kCategoryTable, out); }
inline Category ParseCategory(std::string_view s, Category def = Category::Info) { Category v = def; TryParseCategory(s, v); return v; }

inline std::string_view ToString(TargetTeam v) { return detail::LookupToString(v, detail::kTargetTeamTable, "All"); }
inline bool TryParseTargetTeam(std::string_view s, TargetTeam& out) { return detail::LookupTryParse(s, detail::kTargetTeamTable, out); }
inline TargetTeam ParseTargetTeam(std::string_view s, TargetTeam def = TargetTeam::All) { TargetTeam v = def; TryParseTargetTeam(s, v); return v; }

inline std::string_view ToString(Visibility v) { return detail::LookupToString(v, detail::kVisibilityTable, "Always"); }
inline bool TryParseVisibility(std::string_view s, Visibility& out) { return detail::LookupTryParse(s, detail::kVisibilityTable, out); }
inline Visibility ParseVisibility(std::string_view s, Visibility def = Visibility::Always) { Visibility v = def; TryParseVisibility(s, v); return v; }

inline std::string_view ToString(Channel v) { return detail::LookupToString(v, detail::kChannelTable, "Toast"); }
inline bool TryParseChannel(std::string_view s, Channel& out) { return detail::LookupTryParse(s, detail::kChannelTable, out); }
inline Channel ParseChannel(std::string_view s, Channel def = Channel::Toast) { Channel v = def; TryParseChannel(s, v); return v; }

inline std::string_view ToString(DismissBehavior v) { return detail::LookupToString(v, detail::kDismissBehaviorTable, "Once"); }
inline bool TryParseDismissBehavior(std::string_view s, DismissBehavior& out) { return detail::LookupTryParse(s, detail::kDismissBehaviorTable, out); }
inline DismissBehavior ParseDismissBehavior(std::string_view s, DismissBehavior def = DismissBehavior::Once) { DismissBehavior v = def; TryParseDismissBehavior(s, v); return v; }

inline std::string_view ToString(MatchPhase v) { return detail::LookupToString(v, detail::kMatchPhaseTable, "LiveRound"); }
inline bool TryParseMatchPhase(std::string_view s, MatchPhase& out) { return detail::LookupTryParse(s, detail::kMatchPhaseTable, out); }
inline MatchPhase ParseMatchPhase(std::string_view s, MatchPhase def = MatchPhase::LiveRound) { MatchPhase v = def; TryParseMatchPhase(s, v); return v; }

inline std::string_view ToString(SkipReason v) { return detail::LookupToString(v, detail::kSkipReasonTable, "None"); }
inline bool TryParseSkipReason(std::string_view s, SkipReason& out) { return detail::LookupTryParse(s, detail::kSkipReasonTable, out); }
inline SkipReason ParseSkipReason(std::string_view s, SkipReason def = SkipReason::None) { SkipReason v = def; TryParseSkipReason(s, v); return v; }

inline std::string_view ToString(HudSlotKind v) { return detail::LookupToString(v, detail::kHudSlotKindTable, "Card"); }
inline bool TryParseHudSlotKind(std::string_view s, HudSlotKind& out) { return detail::LookupTryParse(s, detail::kHudSlotKindTable, out); }
inline HudSlotKind ParseHudSlotKind(std::string_view s, HudSlotKind def = HudSlotKind::Card) { HudSlotKind v = def; TryParseHudSlotKind(s, v); return v; }

} // namespace s2m_advertsystem
