#pragma once

#include "core/advert_types.h"
#include "core/config_models.h"
#include "core/interactive_engine.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace s2m_advertsystem
{

class JsonValue;

/// External integrations: Discord Webhook HTTP reporting and s2m_advert_push JSON/Base64 dispatch.
class ExternalService
{
public:
    using PushExecutorFn = std::function<bool(const PushPayload& payload, std::string& outMessage)>;

    /// Binds non-owning plugin configuration.
    void Initialize(const AdvertConfig* config);

    /// Posts an admin broadcast summary embed to Discord when discord.send_admin_broadcasts is enabled.
    bool SendDiscordBroadcast(
        const std::string& title,
        const std::string& text,
        Tone tone = Tone::Info,
        const std::string& badge = "",
        const std::string& contextLabel = "") const;

    /// Posts a finished poll result embed to Discord when discord.send_poll_results is enabled.
    bool SendDiscordPollResult(
        const PollResult& result,
        const std::string& mapName = "",
        const std::string& startedBy = "") const;

    /// Posts a finished map pulse feedback embed to Discord when discord.send_feedback_summaries and feedback.post_to_discord are enabled.
    bool SendDiscordFeedback(
        const PollResult& result,
        const std::string& mapName = "") const;

    /// Posts a FeedbackHistoryEntry summary embed to Discord.
    bool SendDiscordFeedback(const FeedbackHistoryEntry& entry) const;

    /// Validates, decodes (raw JSON or base64:), and dispatches a s2m_advert_push payload to executor.
    bool DispatchPushCommand(
        const std::string& rawArg,
        const PushExecutorFn& executor,
        std::string& outMessage) const;

private:
    bool CanPostDiscord() const noexcept;
    bool PostDiscordEmbed(
        Tone tone,
        const std::string& title,
        const std::string& description,
        const std::vector<std::pair<std::string, std::string>>& fields) const;
    bool PostDiscordWebhook(const JsonValue& payload) const;

    const AdvertConfig* m_config = nullptr;
};

} // namespace s2m_advertsystem
