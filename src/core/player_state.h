#pragma once

#include "core/advert_types.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace s2m_advertsystem
{

/// Single player-visible inbox entry stored in the per-slot 15-item ring buffer.
struct InboxRecord
{
    int64_t timestamp_epoch = 0;
    std::string id;
    Channel channel = Channel::Toast;
    Tone tone = Tone::Info;
    Category category = Category::Info;
    std::string title;
    std::string text;
    std::string action_command;
};

/// Queued notification awaiting satisfied player/round visibility conditions.
struct DeferredDelivery
{
    std::string key;
    std::string entry_id;
    Visibility visibility = Visibility::Always;
    int64_t expires_at_ms = 0;
    int coalesce_count = 1;
    Channel channel = Channel::Toast;
    Tone tone = Tone::Info;
    Category category = Category::Ad;
    Priority priority = Priority::Normal;
    std::string title;
    std::string text;
    std::string chat_text;
    std::string badge;
    std::string action_command;
    std::string accept_label;
    std::string decline_label;
    DismissBehavior dismiss_behavior = DismissBehavior::Once;
    int snooze_hours = 24;
    std::string sound_event;
    float duration_seconds = 0.0f;
    bool record_inbox = true;
};

/// Ephemeral per-slot runtime state for a connected player (slots 0..63).
struct PlayerSlotState
{
    static constexpr size_t kMaxInboxRecords = 15;

    bool active = false;
    int slot = -1;
    uint64_t steam_id64 = 0;
    int user_id = -1;
    std::string name;
    int team = 0;
    int ping = 0;
    bool is_alive = false;
    std::string language;

    int64_t connected_at_epoch = 0;
    int64_t welcome_due_epoch = 0;
    bool welcomed = false;
    bool public_join_announced = false;

    int64_t last_combat_ms = 0;
    int64_t last_sound_ms = 0;

    std::deque<int64_t> toast_timestamps_ms;
    std::deque<int64_t> prompt_timestamps_ms;
    std::unordered_map<std::string, int64_t> item_cooldown_until_ms;
    std::unordered_map<std::string, int> item_session_shows;
    std::unordered_map<std::string, int64_t> coalesce_history;

    std::deque<DeferredDelivery> deferred_queue;
    std::deque<InboxRecord> inbox;

    /// Resets all fields for reuse when a player disconnects or a slot is cleared.
    void Reset(int slotIndex = -1)
    {
        active = false;
        slot = slotIndex;
        steam_id64 = 0;
        user_id = -1;
        name.clear();
        team = 0;
        ping = 0;
        is_alive = false;
        language.clear();
        connected_at_epoch = 0;
        welcome_due_epoch = 0;
        welcomed = false;
        public_join_announced = false;
        last_combat_ms = 0;
        last_sound_ms = 0;
        toast_timestamps_ms.clear();
        prompt_timestamps_ms.clear();
        item_cooldown_until_ms.clear();
        item_session_shows.clear();
        coalesce_history.clear();
        deferred_queue.clear();
        inbox.clear();
    }

    /// Appends a record to the bounded inbox ring buffer (drops oldest beyond maxInbox).
    void PushInbox(InboxRecord record, size_t maxInbox = kMaxInboxRecords)
    {
        if (maxInbox == 0)
        {
            inbox.clear();
            return;
        }
        while (inbox.size() >= maxInbox)
        {
            inbox.pop_front();
        }
        inbox.push_back(std::move(record));
    }

    /// Evaluates whether a visibility rule is currently satisfied for a player.
    static bool IsVisibilitySatisfied(
        Visibility visibility,
        MatchPhase phase,
        float combatSafeSec,
        bool isAlive,
        int team,
        int64_t nowMs,
        int64_t lastCombatMs)
    {
        switch (visibility)
        {
        case Visibility::Always:
            return true;
        case Visibility::Warmup:
            return phase == MatchPhase::Warmup;
        case Visibility::FreezeTime:
            return phase == MatchPhase::FreezeTime;
        case Visibility::LiveRound:
            return phase == MatchPhase::LiveRound;
        case Visibility::RoundEnd:
            return phase == MatchPhase::RoundEnd;
        case Visibility::DeadOrSpec:
            return !isAlive || team == 1;
        case Visibility::AliveOnly:
            return isAlive;
        case Visibility::CombatSafe:
        {
            if (!isAlive || phase != MatchPhase::LiveRound || lastCombatMs <= 0)
                return true;
            const int64_t safeMs = combatSafeSec > 0.0f
                ? static_cast<int64_t>(combatSafeSec * 1000.0f)
                : 0;
            return (nowMs - lastCombatMs) >= safeMs;
        }
        }
        return true;
    }

    /// Enqueues a deferred delivery, coalescing matching keys and enforcing bounded capacity.
    bool EnqueueDeferred(DeferredDelivery item, int maxQueue)
    {
        if (maxQueue <= 0)
            return false;

        if (item.coalesce_count < 1)
            item.coalesce_count = 1;

        if (!item.key.empty())
        {
            for (auto& existing : deferred_queue)
            {
                if (existing.key == item.key)
                {
                    existing.coalesce_count += item.coalesce_count;
                    existing.expires_at_ms = std::max(existing.expires_at_ms, item.expires_at_ms);
                    if (static_cast<int>(item.priority) > static_cast<int>(existing.priority))
                        existing.priority = item.priority;
                    existing.entry_id = std::move(item.entry_id);
                    existing.visibility = item.visibility;
                    existing.channel = item.channel;
                    existing.tone = item.tone;
                    existing.category = item.category;
                    existing.title = std::move(item.title);
                    existing.text = std::move(item.text);
                    existing.chat_text = std::move(item.chat_text);
                    existing.badge = std::move(item.badge);
                    existing.action_command = std::move(item.action_command);
                    existing.accept_label = std::move(item.accept_label);
                    existing.decline_label = std::move(item.decline_label);
                    existing.dismiss_behavior = item.dismiss_behavior;
                    existing.snooze_hours = item.snooze_hours;
                    existing.sound_event = std::move(item.sound_event);
                    existing.duration_seconds = item.duration_seconds;
                    existing.record_inbox = item.record_inbox;
                    return true;
                }
            }
        }

        const size_t cap = static_cast<size_t>(maxQueue);
        while (deferred_queue.size() >= cap)
        {
            const bool allStrictlyHigher = std::all_of(
                deferred_queue.begin(),
                deferred_queue.end(),
                [&](const DeferredDelivery& queued) {
                    return static_cast<int>(queued.priority) > static_cast<int>(item.priority);
                });
            if (allStrictlyHigher)
                return false;

            auto victim = std::find_if(
                deferred_queue.begin(),
                deferred_queue.end(),
                [&](const DeferredDelivery& queued) {
                    return queued.priority != Priority::Critical &&
                           static_cast<int>(queued.priority) <= static_cast<int>(item.priority);
                });

            if (victim == deferred_queue.end())
            {
                if (item.priority == Priority::Critical)
                    victim = deferred_queue.begin();
                else
                    return false;
            }

            deferred_queue.erase(victim);
        }

        deferred_queue.push_back(std::move(item));
        return true;
    }

    /// Convenience overload setting key, visibility, and TTL relative to nowMs.
    bool EnqueueDeferred(
        std::string key,
        Visibility visibility,
        int ttlSeconds,
        int64_t nowMs,
        int maxQueue,
        DeferredDelivery payload)
    {
        payload.key = std::move(key);
        payload.visibility = visibility;
        payload.expires_at_ms = nowMs + static_cast<int64_t>(std::max(0, ttlSeconds)) * 1000LL;
        return EnqueueDeferred(std::move(payload), maxQueue);
    }

    /// Drops all deferred entries whose TTL has expired (expires_at_ms <= nowMs).
    size_t PurgeExpiredDeferred(int64_t nowMs)
    {
        const size_t before = deferred_queue.size();
        deferred_queue.erase(
            std::remove_if(
                deferred_queue.begin(),
                deferred_queue.end(),
                [nowMs](const DeferredDelivery& item) {
                    return item.expires_at_ms <= nowMs;
                }),
            deferred_queue.end());
        return before - deferred_queue.size();
    }

    /// Purges expired entries, then pops and returns entries satisfying isVisibleFn in FIFO order.
    std::vector<DeferredDelivery> PopReadyDeferred(
        int64_t nowMs,
        const std::function<bool(Visibility)>& isVisibleFn)
    {
        PurgeExpiredDeferred(nowMs);

        std::vector<DeferredDelivery> ready;
        std::deque<DeferredDelivery> remaining;
        for (auto& item : deferred_queue)
        {
            if (!isVisibleFn || isVisibleFn(item.visibility))
                ready.push_back(std::move(item));
            else
                remaining.push_back(std::move(item));
        }
        deferred_queue = std::move(remaining);
        return ready;
    }

    /// Purges expired entries and pops items satisfied under the given match phase and combat state.
    std::vector<DeferredDelivery> PopReadyDeferred(
        int64_t nowMs,
        MatchPhase phase,
        float combatSafeSec,
        bool isAlive)
    {
        return PopReadyDeferred(nowMs, [&](Visibility visibility) {
            return IsVisibilitySatisfied(
                visibility,
                phase,
                combatSafeSec,
                isAlive,
                team,
                nowMs,
                last_combat_ms);
        });
    }
};

/// Fixed 64-slot O(1) lookup table indexed by CS2 player slot (0..63).
class SlotStateTable
{
public:
    static constexpr int kMaxSlots = 64;

    SlotStateTable() { ResetAll(); }

    PlayerSlotState* Get(int slot)
    {
        if (slot < 0 || slot >= kMaxSlots)
            return nullptr;
        return &slots_[static_cast<size_t>(slot)];
    }

    const PlayerSlotState* Get(int slot) const
    {
        if (slot < 0 || slot >= kMaxSlots)
            return nullptr;
        return &slots_[static_cast<size_t>(slot)];
    }

    PlayerSlotState* FindBySteamId(uint64_t steamId64)
    {
        if (steamId64 == 0)
            return nullptr;
        for (auto& s : slots_)
        {
            if (s.active && s.steam_id64 == steamId64)
                return &s;
        }
        return nullptr;
    }

    PlayerSlotState* GetActive(int slot)
    {
        if (slot < 0 || slot >= kMaxSlots)
            return nullptr;
        auto& s = slots_[static_cast<size_t>(slot)];
        return s.active ? &s : nullptr;
    }

    const PlayerSlotState* GetActive(int slot) const
    {
        if (slot < 0 || slot >= kMaxSlots)
            return nullptr;
        const auto& s = slots_[static_cast<size_t>(slot)];
        return s.active ? &s : nullptr;
    }

    const PlayerSlotState* FindBySteamId(uint64_t steamId64) const
    {
        if (steamId64 == 0)
            return nullptr;
        for (const auto& s : slots_)
        {
            if (s.active && s.steam_id64 == steamId64)
                return &s;
        }
        return nullptr;
    }

    PlayerSlotState* FindByUserId(int userId)
    {
        if (userId < 0)
            return nullptr;
        for (auto& s : slots_)
        {
            if (s.active && s.user_id == userId)
                return &s;
        }
        return nullptr;
    }

    const PlayerSlotState* FindByUserId(int userId) const
    {
        if (userId < 0)
            return nullptr;
        for (const auto& s : slots_)
        {
            if (s.active && s.user_id == userId)
                return &s;
        }
        return nullptr;
    }

    void ResetSlot(int slot)
    {
        if (slot < 0 || slot >= kMaxSlots)
            return;
        slots_[static_cast<size_t>(slot)].Reset(slot);
    }

    void ResetAll()
    {
        for (int i = 0; i < kMaxSlots; ++i)
            slots_[static_cast<size_t>(i)].Reset(i);
    }

    int ActiveCount() const
    {
        int count = 0;
        for (const auto& s : slots_)
        {
            if (s.active)
                ++count;
        }
        return count;
    }

    size_t TotalDeferredCount() const
    {
        size_t total = 0;
        for (const auto& s : slots_)
        {
            if (s.active)
                total += s.deferred_queue.size();
        }
        return total;
    }

    std::array<PlayerSlotState, kMaxSlots>& Slots() { return slots_; }
    const std::array<PlayerSlotState, kMaxSlots>& Slots() const { return slots_; }

private:
    std::array<PlayerSlotState, kMaxSlots> slots_{};
};

} // namespace s2m_advertsystem
