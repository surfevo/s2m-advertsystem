#pragma once

#include "core/config_models.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace s2m_advertsystem
{

/// Clean snake_case JSON encoders and decoders for config, persistence, snapshots, and RCON pushes.
class JsonCodec
{
public:
    static std::string EncodeConfig(const AdvertConfig& cfg, bool pretty = true);
    static bool DecodeConfig(const std::string& jsonText, AdvertConfig& outCfg, std::vector<std::string>& outWarnings);

    static std::string EncodePlayers(const std::map<uint64_t, PlayerPersistentProfile>& players, bool pretty = true);
    static bool DecodePlayers(const std::string& jsonText, std::map<uint64_t, PlayerPersistentProfile>& outPlayers, std::string& outError);

    static std::string EncodeAnalytics(const AnalyticsData& data, bool pretty = true);
    static bool DecodeAnalytics(const std::string& jsonText, AnalyticsData& outData, std::string& outError);

    static std::string EncodeStateSnapshot(const LiveStateSnapshot& snapshot, bool pretty = true);

    static bool DecodePushPayload(const std::string& rawOrBase64, PushPayload& outPayload, std::string& outError);
};

} // namespace s2m_advertsystem
