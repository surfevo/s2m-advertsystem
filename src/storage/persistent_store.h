#pragma once

#include "core/advert_types.h"
#include "core/config_models.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

namespace s2m_advertsystem
{

/// Pure C++20 atomic JSON persistence store for players.json, analytics.json, and state.json.
class PersistentStore
{
public:
    /// Configures the data directory containing players.json, analytics.json, and state.json.
    void Initialize(const std::string& dataDir);

    /// Ensures the data directory exists and loads players.json and analytics.json if present.
    /// Missing files are treated as empty initial state; corrupted files record LastError() without throwing.
    bool Load();

    /// Atomically flushes dirty players/analytics files and optionally state.json via <file>.tmp + rename.
    bool FlushIfDirty(const LiveStateSnapshot* snapshot = nullptr, bool forceState = false);

    const std::filesystem::path& DataDir() const noexcept { return data_dir_; }
    std::filesystem::path PlayersPath() const { return data_dir_ / "players.json"; }
    std::filesystem::path AnalyticsPath() const { return data_dir_ / "analytics.json"; }
    std::filesystem::path StatePath() const { return data_dir_ / "state.json"; }

    bool IsPlayersDirty() const noexcept { return players_dirty_; }
    bool IsAnalyticsDirty() const noexcept { return analytics_dirty_; }
    const std::string& LastError() const noexcept { return last_error_; }

    // --- Player profile APIs ---

    /// Returns an existing profile or inserts a new default profile for non-zero SteamId64.
    PlayerPersistentProfile& GetOrCreatePlayer(uint64_t steamId);

    /// Finds a player profile by SteamId64 without creating one or marking dirty.
    const PlayerPersistentProfile* FindPlayer(uint64_t steamId) const noexcept;

    /// Read-only view of all loaded/tracked player profiles keyed by SteamId64.
    const std::map<uint64_t, PlayerPersistentProfile>& Players() const noexcept { return players_; }

    bool IsCategoryMuted(uint64_t steamId, Category cat) const noexcept;
    bool ToggleCategoryMute(uint64_t steamId, Category cat);

    bool IsHudEnabled(uint64_t steamId) const noexcept;
    void SetHudEnabled(uint64_t steamId, bool enabled);

    bool IsSoundsMuted(uint64_t steamId) const noexcept;
    void SetSoundsMuted(uint64_t steamId, bool muted);

    void SetLanguageOverride(uint64_t steamId, const std::string& lang);
    void MarkSessionStart(uint64_t steamId, int64_t nowUtcEpoch = 0);
    void AddPlaytimeMinutes(uint64_t steamId, double minutes, int64_t nowUtcEpoch = 0);
    void SetLastSeenChangelogVersion(uint64_t steamId, const std::string& version);

    /// Returns true if itemId is permanently dismissed or currently snoozed past nowUtcEpoch.
    bool IsDismissedOrSnoozed(uint64_t steamId, const std::string& itemId, int64_t nowUtcEpoch, bool& outIsSnoozed) const noexcept;
    bool IsDismissedOrSnoozed(uint64_t steamId, const std::string& itemId, int64_t nowUtcEpoch = 0) const noexcept;

    void DismissForever(uint64_t steamId, const std::string& itemId);
    void SnoozeItem(uint64_t steamId, const std::string& itemId, int snoozeHours, int64_t nowUtcEpoch = 0);
    void IncrementLifetimeShow(uint64_t steamId, const std::string& itemId);

    // --- Analytics APIs ---

    void RecordImpression(const std::string& itemId, int64_t nowUtcEpoch = 0);
    void RecordDeferred(const std::string& itemId);
    void RecordClick(const std::string& itemId);
    void RecordDismiss(const std::string& itemId);
    void RecordOptOutAfter(const std::string& itemId);
    void RecordPollHistory(const PollHistoryEntry& rec);
    void RecordFeedbackHistory(const FeedbackHistoryEntry& rec);
    void RecordAudioAnnouncement();

    const AnalyticsData& Analytics() const noexcept { return analytics_; }

private:
    static int64_t ResolveEpoch(int64_t nowUtcEpoch) noexcept;
    static bool ReadFileText(const std::filesystem::path& path, std::string& outText, std::string& outError);
    static bool AtomicWriteFile(const std::filesystem::path& targetPath, const std::string& content, std::string& outError);

    std::filesystem::path data_dir_;
    std::map<uint64_t, PlayerPersistentProfile> players_;
    std::map<uint64_t, double> playtime_remainder_;
    AnalyticsData analytics_;
    PlayerPersistentProfile dummy_profile_;
    bool players_dirty_ = false;
    bool analytics_dirty_ = false;
    std::string last_error_;
};

} // namespace s2m_advertsystem
