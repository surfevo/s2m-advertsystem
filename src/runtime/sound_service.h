#pragma once

#include "core/advert_types.h"
#include "core/config_models.h"
#include "core/player_state.h"
#include "storage/persistent_store.h"

#include <cstdint>
#include <string>
#include <string_view>

class ISource2ModGameSystems;

namespace s2m_advertsystem
{

/// Sound playback and .vsndevts precache service wrapping ISource2ModSounds and ISource2ModGameSystems.
class SoundService
{
public:
    SoundService() = default;
    ~SoundService() { Unload(); }

    SoundService(const SoundService&) = delete;
    SoundService& operator=(const SoundService&) = delete;
    SoundService(SoundService&&) = delete;
    SoundService& operator=(SoundService&&) = delete;

    /// Binds non-owning configuration and persistent preference dependencies.
    void Initialize(const AdvertConfig* config, PersistentStore* store = nullptr);

    /// Registers the BuildGameSessionManifest precache hook when ISource2ModGameSystems is available.
    void Load();

    /// Unregisters and destroys the active game system hook if present.
    void Unload();

    /// Hooks BuildGameSessionManifest on gameSystems to precache config.audio.precache_sound_event_files.
    bool PrecacheSoundEvents(ISource2ModGameSystems* gameSystems);

    /// Plays a sound event to a single player slot, honoring enable_sounds, mute prefs, cooldown, and default volume.
    bool TryPlaySound(
        int slot,
        PlayerSlotState& playerState,
        const std::string& soundEvent,
        float volumeMult = 1.0f,
        float pitch = 1.0f,
        bool bypassCooldown = false,
        int64_t nowMs = 0) const;

    /// Plays a sound event to all human recipients when sounds are enabled (bypasses per-player mute/cooldown).
    bool TryPlaySoundToAll(
        const std::string& soundEvent,
        float volumeMult = 1.0f,
        float pitch = 1.0f) const;

    /// Returns the configured default SoundEvent name for a notification channel, or an empty string.
    const std::string& DefaultSoundForChannel(Channel channel) const noexcept;

    /// Finds a configured AudioClipConfig by id, or nullptr when absent.
    const AudioClipConfig* FindAudioClip(std::string_view clipId) const noexcept;

private:
    float ComputeEffectiveVolume(float volumeMult) const noexcept;
    float ComputeEffectivePitch(float pitch) const noexcept;

    const AdvertConfig* m_config = nullptr;
    PersistentStore* m_store = nullptr;
    ISource2ModGameSystems* m_gameSystems = nullptr;
    int m_gsId = 0;
};

} // namespace s2m_advertsystem
