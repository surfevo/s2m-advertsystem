#pragma once

#include "core/advert_types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace s2m_advertsystem
{

/// Single row inside a Stats (HudStats) or Tracker (HudTracker) payload.
struct SlotHudRow
{
    std::string label;
    std::string sub;
    std::string value;
    Tone tone = Tone::Neutral;
    float progress = -1.0f;
    bool done = false;
};

/// SDK-free representation of a payload rendered on one of the three single-instance HUD slots.
struct SlotHudPayload
{
    HudSlotKind kind = HudSlotKind::Card;
    std::string tag;
    std::string title;
    std::string subtitle;
    Tone tone = Tone::Neutral;
    Tone bar_tone = Tone::Ok;
    float bar = -1.0f;
    std::vector<SlotHudRow> rows;
    std::string foot_left_label;
    std::string foot_left_value;
    Tone foot_left_tone = Tone::Accent;
    std::string foot_right_label;
    std::string foot_right_value;
    Tone foot_right_tone = Tone::Warn;
    std::string footer;
    int64_t expires_at_ms = 0;
};

/// Returns true when an auto-triggered interactive menu must defer to an already open menu.
inline constexpr bool ShouldDeferAutoMenu(bool hasOpenMenu, bool isAutoTriggered) noexcept
{
    return hasOpenMenu && isAutoTriggered;
}

/// Pure C++20 single-slot HUD arbitrator managing persistent widgets vs. overlapping transients.
class SlotArbitrator
{
public:
    static constexpr int kMaxSlots = 64;
    static constexpr size_t kNumSlotKinds = 3;

    /// Registers or updates the persistent widget on (slot, kind).
    /// Returns true if the caller should render it immediately (no transient currently holds the slot).
    bool SetPersistent(int slot, HudSlotKind kind, SlotHudPayload payload);

    /// Clears the persistent widget on (slot, kind).
    /// Returns true if a persistent widget was cleared and no transient currently holds the slot.
    bool ClearPersistent(int slot, HudSlotKind kind);

    /// Pushes or replaces (by non-empty ownerKey) a transient overlay onto (slot, kind).
    /// expiresAtMs <= 0 disables automatic expiration (manual PopTransient only).
    void PushTransient(
        int slot,
        HudSlotKind kind,
        const std::string& ownerKey,
        SlotHudPayload payload,
        int64_t expiresAtMs);

    /// Removes the transient matching ownerKey on (slot, kind).
    /// If the removed entry held the visible top, populates either outRestore or outClear.
    bool PopTransient(
        int slot,
        HudSlotKind kind,
        const std::string& ownerKey,
        std::optional<SlotHudPayload>& outRestore,
        bool& outClear);

    /// Sweeps expired transients across all slots and emits newly uncovered restores or slot clears.
    void TickExpirations(
        int64_t nowMs,
        std::vector<std::pair<int, SlotHudPayload>>& outRestores,
        std::vector<std::pair<int, HudSlotKind>>& outClears);

    /// Clears both persistent and transient state for a slot so opted-out/disconnected players never restore.
    void OnPlayerOptOutOrDisconnect(int slot);

    /// Clears arbitration state across all slots.
    void ResetAll();

    bool HasPersistent(int slot, HudSlotKind kind) const noexcept;
    bool HasActiveTransient(int slot, HudSlotKind kind) const noexcept;
    std::optional<SlotHudPayload> ActivePayload(int slot, HudSlotKind kind) const;

private:
    struct TransientEntry
    {
        uint64_t seq = 0;
        std::string owner_key;
        SlotHudPayload payload;
        int64_t expires_at_ms = 0;
    };

    struct KindSlotState
    {
        std::optional<SlotHudPayload> persistent;
        std::vector<TransientEntry> transients;
    };

    using PlayerSlots = std::array<KindSlotState, kNumSlotKinds>;

    KindSlotState* GetState(int slot, HudSlotKind kind) noexcept;
    const KindSlotState* GetState(int slot, HudSlotKind kind) const noexcept;

    std::array<PlayerSlots, kMaxSlots> slots_{};
    uint64_t next_seq_ = 1;
};

} // namespace s2m_advertsystem
