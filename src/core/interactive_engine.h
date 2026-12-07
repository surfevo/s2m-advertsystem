#pragma once

#include "core/advert_types.h"
#include "core/config_models.h"
#include "core/player_state.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace s2m_advertsystem
{

/// Single option input when starting a live poll or map pulse survey.
struct PollOptionInput
{
    std::string label;
    std::string action_command;
};

/// Parameters used to start a live poll or feedback pulse.
struct PollRequest
{
    std::string eyebrow;
    std::string question;
    std::vector<PollOptionInput> options;
    int duration_seconds = 30;
    std::string started_by = "Admin";
    float min_win_percent = 0.0f;
    bool is_feedback = false;
};

/// Outcome of a single player vote submission.
struct PollVoteOutcome
{
    bool accepted = false;
    bool changed_vote = false;
    int option_index = -1;
    std::string error_key;
};

/// Final tallied result returned when a poll finishes or is stopped early.
struct PollResult
{
    bool had_winner = false;
    bool is_tie = false;
    int winner_index = -1;
    std::string winner_label;
    std::string winner_command;
    float winner_percent = 0.0f;
    int total_votes = 0;
    std::vector<int> counts;
    std::vector<std::string> option_labels;
    bool is_feedback = false;
    std::string eyebrow;
    std::string question;
};

/// Pure C++20 state machine for Live Polls (!anket / !oy) and Map Pulse (!nabiz).
class PollState
{
public:
    static constexpr int kMinDurationSeconds = 10;
    static constexpr int kMaxDurationSeconds = 180;
    static constexpr size_t kMaxOptions = 4;

    /// Builds a PollRequest from FeedbackConfig for Map Pulse (!nabiz) surveys.
    static PollRequest MakeFeedbackRequest(
        const FeedbackConfig& config,
        std::string startedBy = "System",
        std::string eyebrow = "HARITA NABZI");

    /// Starts a new poll, clamping duration (10..180s), filtering blank options, and capping at 4.
    void Start(const PollRequest& request, int64_t nowMs);

    /// Validates and records/changes a player's 1-based vote (tracked by steamId when non-zero, else slot).
    PollVoteOutcome CastVote(uint64_t steamId, int slot, int option1Based, int64_t nowMs = 0);

    /// Finalizes the active poll, computes tie/threshold winner state, and clears active state.
    PollResult Finish(bool announce = true);

    /// Returns true while a poll is currently active.
    bool IsActive() const noexcept { return active_; }

    /// Returns true if a poll is active and nowMs has reached or passed ends_at_ms.
    bool IsExpired(int64_t nowMs) const noexcept { return active_ && nowMs >= ends_at_ms_; }

    /// Returns remaining whole seconds (ceil), or 0 if inactive/expired.
    int RemainingSeconds(int64_t nowMs) const noexcept;

    /// Returns total cast votes across all options.
    int TotalVotes() const noexcept;

    /// Returns the number of active options (0 when inactive).
    int OptionCount() const noexcept { return static_cast<int>(options_.size()); }

    /// Returns per-option vote counts.
    const std::vector<int>& Counts() const noexcept { return votes_; }

    /// Returns trimmed option labels in display order.
    std::vector<std::string> OptionLabels() const;

    /// Returns the trimmed poll question.
    const std::string& Question() const noexcept { return question_; }

    /// Returns the trimmed poll eyebrow label.
    const std::string& Eyebrow() const noexcept { return eyebrow_; }

    /// Returns the initiator name.
    const std::string& StartedBy() const noexcept { return started_by_; }

    /// Returns true if the active poll is a map/server pulse feedback survey.
    bool IsFeedback() const noexcept { return is_feedback_; }

    /// Captures a serializable snapshot for state.json.
    ActivePollSnapshot Snapshot(int64_t nowMs) const;

private:
    bool active_ = false;
    std::string eyebrow_;
    std::string question_;
    std::string started_by_;
    std::vector<PollOptionInput> options_;
    std::vector<int> votes_;
    std::unordered_map<uint64_t, int> votes_by_steamid_;
    std::unordered_map<int, int> votes_by_slot_;
    int64_t started_at_ms_ = 0;
    int64_t ends_at_ms_ = 0;
    float min_win_percent_ = 0.0f;
    bool is_feedback_ = false;
};

/// Single 5 Hz evaluation output from CountdownState::Step().
struct CountdownTick
{
    bool active = false;
    bool finished = false;
    int remaining_sec = 0;
    int pct_step = 0;
    bool sec_changed = false;
    bool step_changed = false;
    std::string formatted_time;
    Tone tone = Tone::Warn;
};

/// Pure C++20 5 Hz monotonic countdown state machine (!gerisayim).
class CountdownState
{
public:
    static constexpr int kMinSeconds = 1;
    static constexpr int kMaxSeconds = 600;

    /// Formats remaining seconds as "M:SS" when >= 60 or "Ns" when < 60.
    static std::string FormatRemainingTime(int seconds);

    /// Starts a countdown clamping duration to 1..600s and initializing monotonic tracking.
    void Start(
        int seconds,
        std::string title,
        std::string subtitle,
        std::string startedBy,
        Tone tone,
        int64_t nowMs);

    /// Stops and clears any active countdown.
    void Stop() noexcept;

    /// Advances countdown state against monotonic nowMs; clears active state when finished.
    CountdownTick Step(int64_t nowMs);

    /// Returns true while a countdown is active.
    bool IsActive() const noexcept { return active_; }

    /// Returns the clamped total countdown duration in seconds.
    int TotalSeconds() const noexcept { return total_sec_; }

    /// Returns remaining whole seconds (ceil), or 0 if inactive/finished.
    int RemainingSeconds(int64_t nowMs) const noexcept;

    /// Returns the countdown title.
    const std::string& Title() const noexcept { return title_; }

    /// Returns the countdown subtitle.
    const std::string& Subtitle() const noexcept { return subtitle_; }

    /// Returns the initiator name.
    const std::string& StartedBy() const noexcept { return started_by_; }

    /// Returns the base tone configured at Start().
    Tone BaseTone() const noexcept { return base_tone_; }

    /// Captures a serializable snapshot for state.json.
    ActiveCountdownSnapshot Snapshot(int64_t nowMs) const;

private:
    bool active_ = false;
    int total_sec_ = 0;
    int64_t start_ms_ = 0;
    int64_t end_ms_ = 0;
    int last_whole_sec_ = 0;
    int last_pct_step_ = 0;
    std::string title_;
    std::string subtitle_;
    std::string started_by_;
    Tone base_tone_ = Tone::Warn;
};

} // namespace s2m_advertsystem
