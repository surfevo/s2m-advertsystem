#include "core/slot_arbitrator.h"

#include <algorithm>

namespace s2m_advertsystem
{
namespace
{

constexpr size_t KindToIndex(HudSlotKind kind) noexcept
{
    switch (kind)
    {
    case HudSlotKind::Card:
        return 0;
    case HudSlotKind::Stats:
        return 1;
    case HudSlotKind::Tracker:
        return 2;
    }
    return 0;
}

constexpr HudSlotKind IndexToKind(size_t index) noexcept
{
    switch (index)
    {
    case 0:
        return HudSlotKind::Card;
    case 1:
        return HudSlotKind::Stats;
    case 2:
        return HudSlotKind::Tracker;
    }
    return HudSlotKind::Card;
}

} // namespace

SlotArbitrator::KindSlotState* SlotArbitrator::GetState(int slot, HudSlotKind kind) noexcept
{
    if (slot < 0 || slot >= kMaxSlots)
        return nullptr;
    return &slots_[static_cast<size_t>(slot)][KindToIndex(kind)];
}

const SlotArbitrator::KindSlotState* SlotArbitrator::GetState(int slot, HudSlotKind kind) const noexcept
{
    if (slot < 0 || slot >= kMaxSlots)
        return nullptr;
    return &slots_[static_cast<size_t>(slot)][KindToIndex(kind)];
}

bool SlotArbitrator::SetPersistent(int slot, HudSlotKind kind, SlotHudPayload payload)
{
    KindSlotState* state = GetState(slot, kind);
    if (!state)
        return false;

    payload.kind = kind;
    state->persistent = std::move(payload);
    return state->transients.empty();
}

bool SlotArbitrator::ClearPersistent(int slot, HudSlotKind kind)
{
    KindSlotState* state = GetState(slot, kind);
    if (!state)
        return false;

    const bool hadPersistent = state->persistent.has_value();
    state->persistent.reset();
    return hadPersistent && state->transients.empty();
}

void SlotArbitrator::PushTransient(
    int slot,
    HudSlotKind kind,
    const std::string& ownerKey,
    SlotHudPayload payload,
    int64_t expiresAtMs)
{
    KindSlotState* state = GetState(slot, kind);
    if (!state)
        return;

    payload.kind = kind;
    payload.expires_at_ms = expiresAtMs;

    if (!ownerKey.empty())
    {
        state->transients.erase(
            std::remove_if(
                state->transients.begin(),
                state->transients.end(),
                [&ownerKey](const TransientEntry& entry) {
                    return entry.owner_key == ownerKey;
                }),
            state->transients.end());
    }

    TransientEntry entry;
    entry.seq = next_seq_++;
    entry.owner_key = ownerKey;
    entry.payload = std::move(payload);
    entry.expires_at_ms = expiresAtMs;
    state->transients.push_back(std::move(entry));
}

bool SlotArbitrator::PopTransient(
    int slot,
    HudSlotKind kind,
    const std::string& ownerKey,
    std::optional<SlotHudPayload>& outRestore,
    bool& outClear)
{
    outRestore.reset();
    outClear = false;

    KindSlotState* state = GetState(slot, kind);
    if (!state || state->transients.empty())
        return false;

    const uint64_t topSeq = state->transients.back().seq;
    const size_t beforeSize = state->transients.size();

    state->transients.erase(
        std::remove_if(
            state->transients.begin(),
            state->transients.end(),
            [&ownerKey](const TransientEntry& entry) {
                return entry.owner_key == ownerKey;
            }),
        state->transients.end());

    if (state->transients.size() == beforeSize)
        return false;

    const bool topRemoved = state->transients.empty() || state->transients.back().seq != topSeq;
    if (topRemoved)
    {
        if (!state->transients.empty())
            outRestore = state->transients.back().payload;
        else if (state->persistent.has_value())
            outRestore = *state->persistent;
        else
            outClear = true;
    }

    return true;
}

void SlotArbitrator::TickExpirations(
    int64_t nowMs,
    std::vector<std::pair<int, SlotHudPayload>>& outRestores,
    std::vector<std::pair<int, HudSlotKind>>& outClears)
{
    outRestores.clear();
    outClears.clear();

    for (int slot = 0; slot < kMaxSlots; ++slot)
    {
        auto& playerKinds = slots_[static_cast<size_t>(slot)];
        for (size_t kindIdx = 0; kindIdx < kNumSlotKinds; ++kindIdx)
        {
            KindSlotState& state = playerKinds[kindIdx];
            if (state.transients.empty())
                continue;

            const uint64_t topSeq = state.transients.back().seq;
            const size_t beforeSize = state.transients.size();

            state.transients.erase(
                std::remove_if(
                    state.transients.begin(),
                    state.transients.end(),
                    [nowMs](const TransientEntry& entry) {
                        return entry.expires_at_ms > 0 && entry.expires_at_ms <= nowMs;
                    }),
                state.transients.end());

            if (state.transients.size() == beforeSize)
                continue;

            const bool topRemoved = state.transients.empty() || state.transients.back().seq != topSeq;
            if (!topRemoved)
                continue;

            if (!state.transients.empty())
                outRestores.emplace_back(slot, state.transients.back().payload);
            else if (state.persistent.has_value())
                outRestores.emplace_back(slot, *state.persistent);
            else
                outClears.emplace_back(slot, IndexToKind(kindIdx));
        }
    }
}

void SlotArbitrator::OnPlayerOptOutOrDisconnect(int slot)
{
    if (slot < 0 || slot >= kMaxSlots)
        return;

    for (auto& kindState : slots_[static_cast<size_t>(slot)])
    {
        kindState.persistent.reset();
        kindState.transients.clear();
    }
}

void SlotArbitrator::ResetAll()
{
    for (int slot = 0; slot < kMaxSlots; ++slot)
        OnPlayerOptOutOrDisconnect(slot);
}

bool SlotArbitrator::HasPersistent(int slot, HudSlotKind kind) const noexcept
{
    const KindSlotState* state = GetState(slot, kind);
    return state && state->persistent.has_value();
}

bool SlotArbitrator::HasActiveTransient(int slot, HudSlotKind kind) const noexcept
{
    const KindSlotState* state = GetState(slot, kind);
    return state && !state->transients.empty();
}

std::optional<SlotHudPayload> SlotArbitrator::ActivePayload(int slot, HudSlotKind kind) const
{
    const KindSlotState* state = GetState(slot, kind);
    if (!state)
        return std::nullopt;

    if (!state->transients.empty())
        return state->transients.back().payload;
    if (state->persistent.has_value())
        return state->persistent;
    return std::nullopt;
}

} // namespace s2m_advertsystem
