#include "core/interactive_engine.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <string_view>
#include <utility>

namespace s2m_advertsystem
{
namespace
{

std::string TrimAscii(std::string_view sv)
{
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
        sv.remove_prefix(1);
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
        sv.remove_suffix(1);
    return std::string(sv);
}

int CeilRemainingSeconds(int64_t nowMs, int64_t endMs, int maxSeconds) noexcept
{
    if (maxSeconds <= 0 || nowMs >= endMs)
        return 0;
    const int64_t maxMs = static_cast<int64_t>(maxSeconds) * 1000LL;
    const int64_t remMs = std::clamp(endMs - nowMs, int64_t{1}, maxMs);
    const int whole = static_cast<int>(std::ceil(static_cast<double>(remMs) / 1000.0));
    return std::clamp(whole, 1, maxSeconds);
}

template <typename MapT, typename KeyT>
PollVoteOutcome RecordVote(MapT& voterMap, KeyT voterKey, int optionIdx, std::vector<int>& votes)
{
    PollVoteOutcome outcome;
    const auto it = voterMap.find(voterKey);
    if (it != voterMap.end())
    {
        const int prevIdx = it->second;
        if (prevIdx == optionIdx)
        {
            outcome.accepted = true;
            outcome.changed_vote = false;
            outcome.option_index = optionIdx;
            return outcome;
        }
        if (prevIdx >= 0 && static_cast<size_t>(prevIdx) < votes.size() && votes[prevIdx] > 0)
            --votes[prevIdx];
        ++votes[optionIdx];
        it->second = optionIdx;
        outcome.accepted = true;
        outcome.changed_vote = true;
        outcome.option_index = optionIdx;
        return outcome;
    }

    voterMap.emplace(voterKey, optionIdx);
    ++votes[optionIdx];
    outcome.accepted = true;
    outcome.changed_vote = false;
    outcome.option_index = optionIdx;
    return outcome;
}

} // namespace

PollRequest PollState::MakeFeedbackRequest(
    const FeedbackConfig& config,
    std::string startedBy,
    std::string eyebrow)
{
    PollRequest req;
    req.eyebrow = std::move(eyebrow);
    req.question = config.question;
    req.duration_seconds = config.duration_seconds;
    req.started_by = std::move(startedBy);
    req.min_win_percent = 0.0f;
    req.is_feedback = true;
    req.options.reserve(config.options.size());
    for (const auto& label : config.options)
    {
        req.options.push_back(PollOptionInput{label, ""});
    }
    return req;
}

void PollState::Start(const PollRequest& request, int64_t nowMs)
{
    const int durationSec = std::clamp(request.duration_seconds, kMinDurationSeconds, kMaxDurationSeconds);

    eyebrow_ = TrimAscii(request.eyebrow);
    question_ = TrimAscii(request.question);
    started_by_ = TrimAscii(request.started_by);
    min_win_percent_ = std::max(0.0f, request.min_win_percent);
    is_feedback_ = request.is_feedback;

    options_.clear();
    options_.reserve(kMaxOptions);
    for (const auto& opt : request.options)
    {
        std::string trimmedLabel = TrimAscii(opt.label);
        if (trimmedLabel.empty())
            continue;
        options_.push_back(PollOptionInput{std::move(trimmedLabel), TrimAscii(opt.action_command)});
        if (options_.size() >= kMaxOptions)
            break;
    }

    if (options_.size() < 2)
    {
        options_.clear();
        options_.push_back(PollOptionInput{"Evet", ""});
        options_.push_back(PollOptionInput{"Hayir", ""});
    }

    votes_.assign(options_.size(), 0);
    votes_by_steamid_.clear();
    votes_by_slot_.clear();
    started_at_ms_ = nowMs;
    ends_at_ms_ = nowMs + static_cast<int64_t>(durationSec) * 1000LL;
    active_ = true;
}

PollVoteOutcome PollState::CastVote(uint64_t steamId, int slot, int option1Based, int64_t nowMs)
{
    if (!active_)
        return PollVoteOutcome{false, false, -1, "poll_inactive"};
    if (IsExpired(nowMs))
        return PollVoteOutcome{false, false, -1, "poll_expired"};
    if (option1Based < 1 || option1Based > static_cast<int>(options_.size()))
        return PollVoteOutcome{false, false, -1, "invalid_option"};

    const int idx = option1Based - 1;
    if (steamId != 0)
        return RecordVote(votes_by_steamid_, steamId, idx, votes_);

    if (slot < 0)
        return PollVoteOutcome{false, false, -1, "invalid_voter"};
    return RecordVote(votes_by_slot_, slot, idx, votes_);
}

PollResult PollState::Finish([[maybe_unused]] bool announce)
{
    PollResult result;
    result.total_votes = TotalVotes();
    result.counts = votes_;
    result.option_labels = OptionLabels();
    result.is_feedback = is_feedback_;
    result.eyebrow = eyebrow_;
    result.question = question_;

    if (active_ && result.total_votes > 0 && !votes_.empty())
    {
        const int maxVotes = *std::max_element(votes_.begin(), votes_.end());
        int maxCount = 0;
        int bestIdx = -1;
        for (size_t i = 0; i < votes_.size(); ++i)
        {
            if (votes_[i] == maxVotes)
            {
                ++maxCount;
                if (bestIdx < 0)
                    bestIdx = static_cast<int>(i);
            }
        }

        const float leaderPct =
            (static_cast<float>(maxVotes) * 100.0f) / static_cast<float>(result.total_votes);
        result.winner_percent = leaderPct;

        if (maxCount > 1)
        {
            result.is_tie = true;
            result.had_winner = false;
            result.winner_index = -1;
            result.winner_label.clear();
            result.winner_command.clear();
        }
        else if (bestIdx >= 0)
        {
            result.is_tie = false;
            result.winner_index = bestIdx;
            result.winner_label = options_[static_cast<size_t>(bestIdx)].label;
            if (leaderPct >= min_win_percent_)
            {
                result.had_winner = true;
                result.winner_command = options_[static_cast<size_t>(bestIdx)].action_command;
            }
            else
            {
                result.had_winner = false;
                result.winner_command.clear();
            }
        }
    }

    active_ = false;
    eyebrow_.clear();
    question_.clear();
    started_by_.clear();
    options_.clear();
    votes_.clear();
    votes_by_steamid_.clear();
    votes_by_slot_.clear();
    started_at_ms_ = 0;
    ends_at_ms_ = 0;
    min_win_percent_ = 0.0f;
    is_feedback_ = false;
    return result;
}

int PollState::RemainingSeconds(int64_t nowMs) const noexcept
{
    if (!active_)
        return 0;
    const int totalSec = static_cast<int>((ends_at_ms_ - started_at_ms_) / 1000LL);
    return CeilRemainingSeconds(nowMs, ends_at_ms_, totalSec);
}

int PollState::TotalVotes() const noexcept
{
    return std::accumulate(votes_.begin(), votes_.end(), 0);
}

std::vector<std::string> PollState::OptionLabels() const
{
    std::vector<std::string> labels;
    labels.reserve(options_.size());
    for (const auto& opt : options_)
        labels.push_back(opt.label);
    return labels;
}

ActivePollSnapshot PollState::Snapshot(int64_t nowMs) const
{
    ActivePollSnapshot snap;
    snap.active = active_;
    if (!active_)
        return snap;
    snap.question = question_;
    snap.options = OptionLabels();
    snap.counts = votes_;
    snap.total_votes = TotalVotes();
    snap.remaining_seconds = RemainingSeconds(nowMs);
    snap.is_feedback = is_feedback_;
    return snap;
}

std::string CountdownState::FormatRemainingTime(int seconds)
{
    if (seconds < 0)
        seconds = 0;
    if (seconds >= 60)
    {
        const int mins = seconds / 60;
        const int secs = seconds % 60;
        return std::to_string(mins) + ":" + (secs < 10 ? "0" : "") + std::to_string(secs);
    }
    return std::to_string(seconds) + "s";
}

void CountdownState::Start(
    int seconds,
    std::string title,
    std::string subtitle,
    std::string startedBy,
    Tone tone,
    int64_t nowMs)
{
    total_sec_ = std::clamp(seconds, kMinSeconds, kMaxSeconds);
    title_ = TrimAscii(title);
    subtitle_ = TrimAscii(subtitle);
    started_by_ = TrimAscii(startedBy);
    base_tone_ = tone;
    start_ms_ = nowMs;
    end_ms_ = nowMs + static_cast<int64_t>(total_sec_) * 1000LL;
    last_whole_sec_ = total_sec_;
    last_pct_step_ = 100;
    active_ = true;
}

void CountdownState::Stop() noexcept
{
    active_ = false;
    total_sec_ = 0;
    start_ms_ = 0;
    end_ms_ = 0;
    last_whole_sec_ = 0;
    last_pct_step_ = 0;
    title_.clear();
    subtitle_.clear();
    started_by_.clear();
    base_tone_ = Tone::Warn;
}

CountdownTick CountdownState::Step(int64_t nowMs)
{
    CountdownTick tick;
    if (!active_)
        return tick;

    if (nowMs >= end_ms_)
    {
        tick.active = false;
        tick.finished = true;
        tick.remaining_sec = 0;
        tick.pct_step = 0;
        tick.sec_changed = (last_whole_sec_ != 0);
        tick.step_changed = (last_pct_step_ != 0);
        tick.formatted_time = "0s";
        tick.tone = Tone::Danger;
        Stop();
        return tick;
    }

    const int64_t totalMs = static_cast<int64_t>(total_sec_) * 1000LL;
    const int64_t remMs = std::clamp(end_ms_ - nowMs, int64_t{1}, totalMs);
    const int wholeSec = CeilRemainingSeconds(nowMs, end_ms_, total_sec_);
    const double rawPct = (static_cast<double>(remMs) * 100.0) / static_cast<double>(totalMs);
    const int pctStep = std::clamp(static_cast<int>(std::lround(rawPct / 5.0)) * 5, 0, 100);

    tick.active = true;
    tick.finished = false;
    tick.remaining_sec = wholeSec;
    tick.pct_step = pctStep;
    tick.sec_changed = (wholeSec != last_whole_sec_);
    tick.step_changed = (pctStep != last_pct_step_);
    tick.formatted_time = FormatRemainingTime(wholeSec);
    tick.tone = (wholeSec <= 5) ? Tone::Danger : base_tone_;

    last_whole_sec_ = wholeSec;
    last_pct_step_ = pctStep;
    return tick;
}

int CountdownState::RemainingSeconds(int64_t nowMs) const noexcept
{
    if (!active_)
        return 0;
    return CeilRemainingSeconds(nowMs, end_ms_, total_sec_);
}

ActiveCountdownSnapshot CountdownState::Snapshot(int64_t nowMs) const
{
    ActiveCountdownSnapshot snap;
    snap.active = active_;
    if (!active_)
        return snap;
    snap.title = title_;
    snap.remaining_seconds = RemainingSeconds(nowMs);
    snap.total_seconds = total_sec_;
    return snap;
}

} // namespace s2m_advertsystem
