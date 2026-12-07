#include "storage/persistent_store.h"

#include "core/json_codec.h"

#include <algorithm>
#include <ctime>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

namespace s2m_advertsystem
{

int64_t PersistentStore::ResolveEpoch(int64_t nowUtcEpoch) noexcept
{
    if (nowUtcEpoch > 0)
        return nowUtcEpoch;
    return static_cast<int64_t>(std::time(nullptr));
}

bool PersistentStore::ReadFileText(const std::filesystem::path& path, std::string& outText, std::string& outError)
{
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open())
    {
        outError = "Failed to open file for reading: " + path.string();
        return false;
    }

    std::ostringstream oss;
    oss << ifs.rdbuf();
    if (ifs.bad())
    {
        outError = "I/O error while reading file: " + path.string();
        return false;
    }

    outText = oss.str();
    return true;
}

bool PersistentStore::AtomicWriteFile(const std::filesystem::path& targetPath, const std::string& content, std::string& outError)
{
    std::error_code ec;
    const std::filesystem::path parent = targetPath.parent_path();
    if (!parent.empty())
    {
        std::filesystem::create_directories(parent, ec);
        if (ec)
        {
            outError = "Failed to create parent directory '" + parent.string() + "': " + ec.message();
            return false;
        }
    }

    std::filesystem::path tmpPath = targetPath;
    tmpPath += ".tmp";

    {
        std::ofstream ofs(tmpPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open())
        {
            outError = "Failed to open temp file for writing: " + tmpPath.string();
            return false;
        }

        if (!content.empty())
            ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        ofs.flush();
        if (!ofs.good())
        {
            ofs.close();
            std::error_code rmEc;
            std::filesystem::remove(tmpPath, rmEc);
            outError = "Failed to flush temp file: " + tmpPath.string();
            return false;
        }

        ofs.close();
        if (ofs.fail())
        {
            std::error_code rmEc;
            std::filesystem::remove(tmpPath, rmEc);
            outError = "Failed to close temp file: " + tmpPath.string();
            return false;
        }
    }

    std::filesystem::rename(tmpPath, targetPath, ec);
    if (ec == std::errc::file_exists)
    {
        std::error_code rmTargetEc;
        std::filesystem::remove(targetPath, rmTargetEc);
        if (!rmTargetEc)
        {
            ec.clear();
            std::filesystem::rename(tmpPath, targetPath, ec);
        }
    }

    if (ec)
    {
        std::error_code rmEc;
        std::filesystem::remove(tmpPath, rmEc);
        outError = "Failed to atomically rename '" + tmpPath.string() + "' -> '" + targetPath.string() + "': " + ec.message();
        return false;
    }

    return true;
}

void PersistentStore::Initialize(const std::string& dataDir)
{
    data_dir_ = std::filesystem::path(dataDir);
    last_error_.clear();
}

bool PersistentStore::Load()
{
    last_error_.clear();
    if (data_dir_.empty())
    {
        last_error_ = "PersistentStore data directory is not initialized";
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(data_dir_, ec);
    if (ec)
    {
        last_error_ = "Failed to create data directory '" + data_dir_.string() + "': " + ec.message();
        return false;
    }

    bool allOk = true;
    std::string combinedErrors;
    auto appendError = [&combinedErrors](const std::string& msg) {
        if (!msg.empty())
        {
            if (!combinedErrors.empty())
                combinedErrors += "; ";
            combinedErrors += msg;
        }
    };

    players_.clear();
    playtime_remainder_.clear();
    players_dirty_ = false;

    const std::filesystem::path playersPath = PlayersPath();
    if (std::filesystem::exists(playersPath, ec) && !ec)
    {
        std::string raw;
        std::string err;
        if (!ReadFileText(playersPath, raw, err))
        {
            allOk = false;
            appendError(err);
        }
        else if (!raw.empty())
        {
            std::map<uint64_t, PlayerPersistentProfile> decoded;
            if (!JsonCodec::DecodePlayers(raw, decoded, err))
            {
                allOk = false;
                appendError("Corrupted players.json: " + err);
            }
            else
            {
                players_ = std::move(decoded);
            }
        }
    }
    else if (ec)
    {
        allOk = false;
        appendError("Failed to stat players.json: " + ec.message());
        ec.clear();
    }

    analytics_ = AnalyticsData{};
    analytics_dirty_ = false;

    const std::filesystem::path analyticsPath = AnalyticsPath();
    if (std::filesystem::exists(analyticsPath, ec) && !ec)
    {
        std::string raw;
        std::string err;
        if (!ReadFileText(analyticsPath, raw, err))
        {
            allOk = false;
            appendError(err);
        }
        else if (!raw.empty())
        {
            AnalyticsData decoded;
            if (!JsonCodec::DecodeAnalytics(raw, decoded, err))
            {
                allOk = false;
                appendError("Corrupted analytics.json: " + err);
            }
            else
            {
                analytics_ = std::move(decoded);
            }
        }
    }
    else if (ec)
    {
        allOk = false;
        appendError("Failed to stat analytics.json: " + ec.message());
    }

    last_error_ = std::move(combinedErrors);
    return allOk;
}

bool PersistentStore::FlushIfDirty(const LiveStateSnapshot* snapshot, bool forceState)
{
    last_error_.clear();
    if (data_dir_.empty())
    {
        last_error_ = "PersistentStore data directory is not initialized";
        return false;
    }

    const bool writeState = (snapshot != nullptr) && (forceState || players_dirty_ || analytics_dirty_);

    bool allOk = true;
    std::string combinedErrors;
    auto appendError = [&combinedErrors](const std::string& msg) {
        if (!msg.empty())
        {
            if (!combinedErrors.empty())
                combinedErrors += "; ";
            combinedErrors += msg;
        }
    };

    if (players_dirty_)
    {
        std::string err;
        if (AtomicWriteFile(PlayersPath(), JsonCodec::EncodePlayers(players_, true), err))
        {
            players_dirty_ = false;
        }
        else
        {
            allOk = false;
            appendError(err);
        }
    }

    if (analytics_dirty_)
    {
        std::string err;
        if (AtomicWriteFile(AnalyticsPath(), JsonCodec::EncodeAnalytics(analytics_, true), err))
        {
            analytics_dirty_ = false;
        }
        else
        {
            allOk = false;
            appendError(err);
        }
    }

    if (writeState)
    {
        std::string err;
        if (!AtomicWriteFile(StatePath(), JsonCodec::EncodeStateSnapshot(*snapshot, true), err))
        {
            allOk = false;
            appendError(err);
        }
    }

    last_error_ = std::move(combinedErrors);
    return allOk;
}

PlayerPersistentProfile& PersistentStore::GetOrCreatePlayer(uint64_t steamId)
{
    if (steamId == 0)
    {
        dummy_profile_ = PlayerPersistentProfile{};
        return dummy_profile_;
    }

    auto [it, inserted] = players_.emplace(steamId, PlayerPersistentProfile{});
    if (inserted)
        players_dirty_ = true;
    return it->second;
}

const PlayerPersistentProfile* PersistentStore::FindPlayer(uint64_t steamId) const noexcept
{
    if (steamId == 0)
        return nullptr;
    auto it = players_.find(steamId);
    return (it != players_.end()) ? &it->second : nullptr;
}

bool PersistentStore::IsCategoryMuted(uint64_t steamId, Category cat) const noexcept
{
    const PlayerPersistentProfile* p = FindPlayer(steamId);
    if (!p)
        return false;
    return std::find(p->muted_categories.begin(), p->muted_categories.end(), cat) != p->muted_categories.end();
}

bool PersistentStore::ToggleCategoryMute(uint64_t steamId, Category cat)
{
    if (steamId == 0)
        return false;

    PlayerPersistentProfile& p = GetOrCreatePlayer(steamId);
    auto it = std::find(p.muted_categories.begin(), p.muted_categories.end(), cat);
    if (it != p.muted_categories.end())
    {
        p.muted_categories.erase(it);
        players_dirty_ = true;
        return false;
    }

    p.muted_categories.push_back(cat);
    players_dirty_ = true;
    return true;
}

bool PersistentStore::IsHudEnabled(uint64_t steamId) const noexcept
{
    const PlayerPersistentProfile* p = FindPlayer(steamId);
    return p ? p->hud_enabled : true;
}

void PersistentStore::SetHudEnabled(uint64_t steamId, bool enabled)
{
    if (steamId == 0)
        return;

    PlayerPersistentProfile& p = GetOrCreatePlayer(steamId);
    if (p.hud_enabled != enabled)
    {
        p.hud_enabled = enabled;
        players_dirty_ = true;
    }
}

bool PersistentStore::IsSoundsMuted(uint64_t steamId) const noexcept
{
    const PlayerPersistentProfile* p = FindPlayer(steamId);
    return p ? p->sounds_muted : false;
}

void PersistentStore::SetSoundsMuted(uint64_t steamId, bool muted)
{
    if (steamId == 0)
        return;

    PlayerPersistentProfile& p = GetOrCreatePlayer(steamId);
    if (p.sounds_muted != muted)
    {
        p.sounds_muted = muted;
        players_dirty_ = true;
    }
}

void PersistentStore::SetLanguageOverride(uint64_t steamId, const std::string& lang)
{
    if (steamId == 0)
        return;

    PlayerPersistentProfile& p = GetOrCreatePlayer(steamId);
    if (p.language_override != lang)
    {
        p.language_override = lang;
        players_dirty_ = true;
    }
}

void PersistentStore::MarkSessionStart(uint64_t steamId, int64_t nowUtcEpoch)
{
    if (steamId == 0)
        return;

    PlayerPersistentProfile& p = GetOrCreatePlayer(steamId);
    p.session_count += 1;
    p.last_seen_epoch = ResolveEpoch(nowUtcEpoch);
    players_dirty_ = true;
}

void PersistentStore::AddPlaytimeMinutes(uint64_t steamId, double minutes, int64_t nowUtcEpoch)
{
    if (steamId == 0 || minutes <= 0.0)
        return;

    PlayerPersistentProfile& p = GetOrCreatePlayer(steamId);
    const double accumulated = playtime_remainder_[steamId] + minutes;
    const int wholeMinutes = static_cast<int>(accumulated);
    playtime_remainder_[steamId] = accumulated - static_cast<double>(wholeMinutes);

    if (wholeMinutes > 0)
    {
        p.total_playtime_minutes += wholeMinutes;
        players_dirty_ = true;
    }

    const int64_t epoch = ResolveEpoch(nowUtcEpoch);
    if (epoch > p.last_seen_epoch)
    {
        p.last_seen_epoch = epoch;
        players_dirty_ = true;
    }
}

void PersistentStore::SetLastSeenChangelogVersion(uint64_t steamId, const std::string& version)
{
    if (steamId == 0)
        return;

    PlayerPersistentProfile& p = GetOrCreatePlayer(steamId);
    if (p.last_seen_changelog_version != version)
    {
        p.last_seen_changelog_version = version;
        players_dirty_ = true;
    }
}

bool PersistentStore::IsDismissedOrSnoozed(
    uint64_t steamId,
    const std::string& itemId,
    int64_t nowUtcEpoch,
    bool& outIsSnoozed) const noexcept
{
    outIsSnoozed = false;
    if (steamId == 0 || itemId.empty())
        return false;

    const PlayerPersistentProfile* p = FindPlayer(steamId);
    if (!p)
        return false;

    if (std::find(p->dismissed_ids.begin(), p->dismissed_ids.end(), itemId) != p->dismissed_ids.end())
        return true;

    const auto it = p->snoozed_until_epoch.find(itemId);
    if (it != p->snoozed_until_epoch.end() && it->second > ResolveEpoch(nowUtcEpoch))
    {
        outIsSnoozed = true;
        return true;
    }

    return false;
}

bool PersistentStore::IsDismissedOrSnoozed(
    uint64_t steamId,
    const std::string& itemId,
    int64_t nowUtcEpoch) const noexcept
{
    bool isSnoozed = false;
    return IsDismissedOrSnoozed(steamId, itemId, nowUtcEpoch, isSnoozed);
}

void PersistentStore::DismissForever(uint64_t steamId, const std::string& itemId)
{
    if (steamId == 0 || itemId.empty())
        return;

    PlayerPersistentProfile& p = GetOrCreatePlayer(steamId);
    if (std::find(p.dismissed_ids.begin(), p.dismissed_ids.end(), itemId) == p.dismissed_ids.end())
    {
        p.dismissed_ids.push_back(itemId);
        players_dirty_ = true;
    }
    if (p.snoozed_until_epoch.erase(itemId) > 0)
        players_dirty_ = true;
}

void PersistentStore::SnoozeItem(uint64_t steamId, const std::string& itemId, int snoozeHours, int64_t nowUtcEpoch)
{
    if (steamId == 0 || itemId.empty() || snoozeHours <= 0)
        return;

    PlayerPersistentProfile& p = GetOrCreatePlayer(steamId);
    const int64_t until = ResolveEpoch(nowUtcEpoch) + static_cast<int64_t>(snoozeHours) * 3600LL;
    p.snoozed_until_epoch[itemId] = until;
    players_dirty_ = true;
}

void PersistentStore::IncrementLifetimeShow(uint64_t steamId, const std::string& itemId)
{
    if (steamId == 0 || itemId.empty())
        return;

    PlayerPersistentProfile& p = GetOrCreatePlayer(steamId);
    p.lifetime_shows[itemId] += 1;
    players_dirty_ = true;
}

void PersistentStore::RecordImpression(const std::string& itemId, int64_t nowUtcEpoch)
{
    analytics_.total_deliveries += 1;
    if (!itemId.empty())
    {
        AnalyticsItemMetrics& m = analytics_.items[itemId];
        m.impressions += 1;
        m.last_shown_epoch = ResolveEpoch(nowUtcEpoch);
    }
    analytics_dirty_ = true;
}

void PersistentStore::RecordDeferred(const std::string& itemId)
{
    if (itemId.empty())
        return;
    analytics_.items[itemId].deferred += 1;
    analytics_dirty_ = true;
}

void PersistentStore::RecordClick(const std::string& itemId)
{
    if (itemId.empty())
        return;
    analytics_.items[itemId].clicks += 1;
    analytics_dirty_ = true;
}

void PersistentStore::RecordDismiss(const std::string& itemId)
{
    if (itemId.empty())
        return;
    analytics_.items[itemId].dismisses += 1;
    analytics_dirty_ = true;
}

void PersistentStore::RecordOptOutAfter(const std::string& itemId)
{
    if (itemId.empty())
        return;
    analytics_.items[itemId].opt_outs_after += 1;
    analytics_dirty_ = true;
}

void PersistentStore::RecordPollHistory(const PollHistoryEntry& rec)
{
    analytics_.total_polls += 1;
    analytics_.poll_history.push_back(rec);
    analytics_dirty_ = true;
}

void PersistentStore::RecordFeedbackHistory(const FeedbackHistoryEntry& rec)
{
    analytics_.feedback_history.push_back(rec);
    analytics_dirty_ = true;
}

void PersistentStore::RecordAudioAnnouncement()
{
    analytics_.total_audio += 1;
    analytics_dirty_ = true;
}

} // namespace s2m_advertsystem
