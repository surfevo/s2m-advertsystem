#include "runtime/sound_service.h"

#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/ISource2ModGameSystems.h>
#include <source2mod/ISource2ModSounds.h>
#include <entity2/entitysystem.h>

#include <algorithm>
#include <chrono>
#include <type_traits>

SOURCE2MOD_GLOBALVARS();

namespace s2m_advertsystem
{
namespace
{

int64_t MonotonicNowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

const std::string kEmptySound;

} // namespace

static_assert(std::is_same_v<Source2ModGameSystemId, int>, "SoundService::m_gsId must match Source2ModGameSystemId");

void SoundService::Initialize(const AdvertConfig* config, PersistentStore* store)
{
    m_config = config;
    m_store = store;
}

void SoundService::Load()
{
    PrecacheSoundEvents(g_pSource2ModGameSystems);
}

void SoundService::Unload()
{
    ISource2ModGameSystems* gameSystems = m_gameSystems ? m_gameSystems : g_pSource2ModGameSystems;
    if (m_gsId != 0 && gameSystems)
    {
        gameSystems->Destroy(m_gsId);
    }
    m_gsId = 0;
    m_gameSystems = nullptr;
}

bool SoundService::PrecacheSoundEvents(ISource2ModGameSystems* gameSystems)
{
    if (!gameSystems || !gameSystems->IsAvailable())
        return false;

    // Handler captures [this] and reads m_config->audio.precache_sound_event_files dynamically,
    // so an already-registered system remains valid across config reloads.
    if (m_gsId != 0)
        return true;

    const Source2ModGameSystemId gsId = gameSystems->Create("s2m-advertsystem");
    if (gsId == 0)
        return false;

    const Source2ModHookId hookId = gameSystems->Hook<EventBuildGameSessionManifest_t>(
        gsId,
        [this](const EventBuildGameSessionManifest_t* msg) {
            if (!msg || !msg->m_pResourceManifest || !m_config)
                return;

            for (const auto& res : m_config->audio.precache_sound_event_files)
            {
                if (!res.empty())
                    msg->m_pResourceManifest->AddResource(res.c_str());
            }
        });

    if (hookId == 0 || !gameSystems->Register(gsId))
    {
        gameSystems->Destroy(gsId);
        return false;
    }

    m_gameSystems = gameSystems;
    m_gsId = gsId;
    return true;
}

bool SoundService::TryPlaySound(
    int slot,
    PlayerSlotState& playerState,
    const std::string& soundEvent,
    float volumeMult,
    float pitch,
    bool bypassCooldown,
    int64_t nowMs) const
{
    if (!g_pSource2ModSounds || !m_config)
        return false;

    if (!m_config->sound.enable_sounds || soundEvent.empty())
        return false;

    if (slot < 0 || slot >= SlotStateTable::kMaxSlots || !playerState.active)
        return false;

    if (m_store && playerState.steam_id64 != 0 && m_store->IsSoundsMuted(playerState.steam_id64))
        return false;

    const int64_t effectiveNowMs = (nowMs > 0) ? nowMs : MonotonicNowMs();
    const int cooldownSec = std::max(0, m_config->sound.sound_cooldown_seconds);
    if (!bypassCooldown && cooldownSec > 0 && playerState.last_sound_ms > 0)
    {
        const int64_t cooldownMs = static_cast<int64_t>(cooldownSec) * 1000LL;
        if ((effectiveNowMs - playerState.last_sound_ms) < cooldownMs)
            return false;
    }

    const float effectiveVolume = ComputeEffectiveVolume(volumeMult);
    if (effectiveVolume <= 0.0f)
        return false;

    const float effectivePitch = ComputeEffectivePitch(pitch);
    const SoundGuid guid = g_pSource2ModSounds->EmitSoundToPlayer(
        CPlayerSlot(slot),
        soundEvent.c_str(),
        effectiveVolume,
        effectivePitch,
        nullptr);
    if (guid == 0)
        return false;

    playerState.last_sound_ms = effectiveNowMs;
    return true;
}

bool SoundService::TryPlaySoundToAll(
    const std::string& soundEvent,
    float volumeMult,
    float pitch) const
{
    if (!g_pSource2ModSounds || !m_config)
        return false;

    if (!m_config->sound.enable_sounds || soundEvent.empty())
        return false;

    const float effectiveVolume = ComputeEffectiveVolume(volumeMult);
    if (effectiveVolume <= 0.0f)
        return false;

    const float effectivePitch = ComputeEffectivePitch(pitch);
    const SoundGuid guid = g_pSource2ModSounds->EmitSoundToAll(
        soundEvent.c_str(),
        effectiveVolume,
        effectivePitch,
        nullptr);
    return guid != 0;
}

const std::string& SoundService::DefaultSoundForChannel(Channel channel) const noexcept
{
    if (!m_config)
        return kEmptySound;

    switch (channel)
    {
    case Channel::Toast:
    case Channel::ToastAndChat:
        return m_config->sound.default_toast_sound;
    case Channel::Pill:
        return m_config->sound.default_pill_sound;
    case Channel::Announce:
        return m_config->sound.default_announce_sound;
    case Channel::Prompt:
        return m_config->sound.default_prompt_sound;
    default:
        return kEmptySound;
    }
}

const AudioClipConfig* SoundService::FindAudioClip(std::string_view clipId) const noexcept
{
    if (!m_config || clipId.empty())
        return nullptr;

    for (const auto& clip : m_config->audio.clips)
    {
        if (clip.id == clipId)
            return &clip;
    }
    return nullptr;
}

float SoundService::ComputeEffectiveVolume(float volumeMult) const noexcept
{
    if (!m_config)
        return 0.0f;

    const float baseVol = std::clamp(m_config->audio.default_volume, 0.0f, 1.0f);
    const float mult = (volumeMult > 0.0f) ? volumeMult : 0.0f;
    return std::clamp(baseVol * mult, 0.0f, 1.0f);
}

float SoundService::ComputeEffectivePitch(float pitch) const noexcept
{
    if (!m_config)
        return 1.0f;

    const float basePitch = (m_config->audio.default_pitch > 0.0f) ? m_config->audio.default_pitch : 1.0f;
    const float mult = (pitch > 0.0f) ? pitch : 1.0f;
    return std::clamp(basePitch * mult, 0.1f, 4.0f);
}

} // namespace s2m_advertsystem
