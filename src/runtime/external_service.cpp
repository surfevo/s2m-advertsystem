#include "runtime/external_service.h"

#include "core/json_codec.h"
#include "core/mini_json.h"
#include "core/text_formatter.h"

#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/ISource2ModHTTP.h>

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <string_view>

SOURCE2MOD_GLOBALVARS();

namespace s2m_advertsystem
{
namespace
{

int ToneToDiscordColor(Tone tone) noexcept
{
    switch (tone)
    {
    case Tone::Neutral:
        return 0x64748B;
    case Tone::Info:
        return 0x38BDF8;
    case Tone::Ok:
        return 0x22C55E;
    case Tone::Warn:
        return 0xF59E0B;
    case Tone::Danger:
        return 0xEF4444;
    case Tone::Accent:
        return 0x818CF8;
    case Tone::Gold:
        return 0xEAB308;
    }
    return 0x38BDF8;
}

bool StartsWithHttpScheme(std::string_view url) noexcept
{
    auto startsWith = [](std::string_view sv, std::string_view prefix) {
        if (sv.size() < prefix.size())
            return false;
        for (size_t i = 0; i < prefix.size(); ++i)
        {
            char a = sv[i];
            if (a >= 'A' && a <= 'Z')
                a = static_cast<char>(a - 'A' + 'a');
            if (a != prefix[i])
                return false;
        }
        return true;
    };
    return startsWith(url, "https://") || startsWith(url, "http://");
}

std::string FormatIso8601UtcNow()
{
    const std::time_t now = std::time(nullptr);
    std::tm utcTm{};
#if defined(_WIN32)
    if (gmtime_s(&utcTm, &now) != 0)
        return {};
#else
    if (!gmtime_r(&now, &utcTm))
        return {};
#endif
    char buf[32]{};
    if (std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &utcTm) == 0)
        return {};
    return std::string(buf);
}

std::string TruncateUtf8(std::string_view text, size_t maxBytes)
{
    if (maxBytes == 0 || text.size() <= maxBytes)
        return std::string(text);

    size_t pos = maxBytes;
    while (pos > 0 && (static_cast<unsigned char>(text[pos]) & 0xC0u) == 0x80u)
        --pos;
    return std::string(text.substr(0, pos));
}

std::string CleanDiscordMultiline(std::string_view raw, size_t maxLen)
{
    std::string out;
    size_t pos = 0;
    while (pos <= raw.size())
    {
        const size_t nl = raw.find('\n', pos);
        const std::string_view line = (nl == std::string_view::npos)
            ? raw.substr(pos)
            : raw.substr(pos, nl - pos);

        const std::string cleaned = TextFormatter::FormatPanorama(line, 0);
        if (!cleaned.empty())
        {
            if (!out.empty())
                out.push_back('\n');
            out.append(cleaned);
        }

        if (nl == std::string_view::npos)
            break;
        pos = nl + 1;
    }

    return TruncateUtf8(out, maxLen);
}

std::string BuildOptionBreakdownDescription(
    const std::vector<std::string>& options,
    const std::vector<int>& counts,
    int totalVotes,
    const std::string& headerLine)
{
    std::ostringstream oss;
    if (!headerLine.empty())
        oss << headerLine << "\n\n";

    const size_t n = options.size();
    for (size_t i = 0; i < n; ++i)
    {
        const int count = (i < counts.size()) ? counts[i] : 0;
        const double pct = (totalVotes > 0)
            ? (static_cast<double>(count) * 100.0 / static_cast<double>(totalVotes))
            : 0.0;
        const std::string cleanOption = TextFormatter::FormatPanorama(options[i], 128);
        oss << (i + 1) << ". **" << (cleanOption.empty() ? "-" : cleanOption) << "** — "
            << count << " oy (%" << std::fixed << std::setprecision(1) << pct << ")";
        if (i + 1 < n)
            oss << '\n';
    }
    return oss.str();
}

} // namespace

void ExternalService::Initialize(const AdvertConfig* config)
{
    m_config = config;
}

bool ExternalService::CanPostDiscord() const noexcept
{
    return m_config != nullptr &&
           m_config->discord.enabled &&
           !m_config->discord.webhook_url.empty() &&
           g_pSource2ModHTTP != nullptr;
}

bool ExternalService::SendDiscordBroadcast(
    const std::string& title,
    const std::string& text,
    Tone tone,
    const std::string& badge,
    const std::string& contextLabel) const
{
    if (!CanPostDiscord() || !m_config->discord.send_admin_broadcasts)
        return false;

    std::string cleanTitle = TextFormatter::FormatPanorama(title, 256);
    if (cleanTitle.empty())
        cleanTitle = "Sunucu Duyurusu";

    std::string cleanDesc = CleanDiscordMultiline(text, 2000);
    if (cleanDesc.empty())
        cleanDesc = cleanTitle;

    std::vector<std::pair<std::string, std::string>> fields;
    if (!badge.empty())
        fields.emplace_back("Etiket", TextFormatter::FormatPanorama(badge, 128));
    if (!contextLabel.empty())
        fields.emplace_back("Kaynak", TextFormatter::FormatPanorama(contextLabel, 128));

    return PostDiscordEmbed(tone, cleanTitle, cleanDesc, fields);
}

bool ExternalService::SendDiscordPollResult(
    const PollResult& result,
    const std::string& mapName,
    const std::string& startedBy) const
{
    if (!CanPostDiscord() || !m_config->discord.send_poll_results)
        return false;

    const std::string prefix = result.eyebrow.empty()
        ? "[Anket Sonucu] "
        : ("[" + TextFormatter::FormatPanorama(result.eyebrow, 48) + "] ");
    const std::string title = TextFormatter::FormatPanorama(prefix + result.question, 256);

    std::string summaryHeader;
    Tone tone = Tone::Info;
    if (result.total_votes <= 0)
    {
        summaryHeader = "Sonuc: Oy kullanilmadi.";
        tone = Tone::Neutral;
    }
    else if (result.is_tie)
    {
        summaryHeader = "Sonuc: Berabere!";
        tone = Tone::Warn;
    }
    else if (result.had_winner)
    {
        std::ostringstream hdr;
        hdr << "Kazanan: **" << TextFormatter::FormatPanorama(result.winner_label, 128)
            << "** (%" << std::fixed << std::setprecision(1) << result.winner_percent << ")";
        summaryHeader = hdr.str();
        tone = Tone::Gold;
    }
    else
    {
        summaryHeader = "Esik degerine ulasilamadi.";
        tone = Tone::Accent;
    }

    const std::string desc = BuildOptionBreakdownDescription(
        result.option_labels,
        result.counts,
        result.total_votes,
        summaryHeader);

    std::vector<std::pair<std::string, std::string>> fields;
    fields.emplace_back("Toplam Oy", std::to_string(result.total_votes));
    if (!mapName.empty())
        fields.emplace_back("Harita", TextFormatter::FormatPanorama(mapName, 128));
    if (!startedBy.empty())
        fields.emplace_back("Baslatan", TextFormatter::FormatPanorama(startedBy, 128));

    return PostDiscordEmbed(tone, title, desc, fields);
}

bool ExternalService::SendDiscordFeedback(
    const PollResult& result,
    const std::string& mapName) const
{
    if (!CanPostDiscord() || !m_config->discord.send_feedback_summaries || !m_config->feedback.post_to_discord)
        return false;

    const std::string title = TextFormatter::FormatPanorama("[Harita Nabzi] " + result.question, 256);
    const std::string desc = BuildOptionBreakdownDescription(
        result.option_labels,
        result.counts,
        result.total_votes,
        result.total_votes > 0 ? "Oyuncu geri bildirim ozeti:" : "Geri bildirim oyu kullanilmadi.");

    std::vector<std::pair<std::string, std::string>> fields;
    fields.emplace_back("Toplam Oy", std::to_string(result.total_votes));
    if (!mapName.empty())
        fields.emplace_back("Harita", TextFormatter::FormatPanorama(mapName, 128));

    return PostDiscordEmbed(Tone::Accent, title, desc, fields);
}

bool ExternalService::SendDiscordFeedback(const FeedbackHistoryEntry& entry) const
{
    PollResult adapter;
    adapter.question = entry.question;
    adapter.option_labels = entry.options;
    adapter.counts = entry.counts;
    adapter.total_votes = entry.total_votes;
    adapter.is_feedback = true;
    return SendDiscordFeedback(adapter, entry.map_name);
}

bool ExternalService::DispatchPushCommand(
    const std::string& rawArg,
    const PushExecutorFn& executor,
    std::string& outMessage) const
{
    outMessage.clear();

    if (rawArg.empty())
    {
        outMessage = "Usage: s2m_advert_push <json|base64:...>";
        return false;
    }

    PushPayload payload;
    std::string decodeError;
    if (!JsonCodec::DecodePushPayload(rawArg, payload, decodeError))
    {
        outMessage = decodeError;
        return false;
    }

    if (!executor)
    {
        outMessage = "Push executor is not configured";
        return false;
    }

    const bool ok = executor(payload, outMessage);
    if (outMessage.empty())
    {
        outMessage = ok
            ? ("Push action '" + payload.action + "' executed")
            : ("Push action '" + payload.action + "' failed");
    }
    return ok;
}

bool ExternalService::PostDiscordEmbed(
    Tone tone,
    const std::string& title,
    const std::string& description,
    const std::vector<std::pair<std::string, std::string>>& fields) const
{
    if (!CanPostDiscord())
        return false;

    JsonValue embed = JsonValue::MakeObject();
    if (!title.empty())
        embed.Set("title", title);
    if (!description.empty())
        embed.Set("description", TruncateUtf8(description, 4096));
    embed.Set("color", ToneToDiscordColor(tone));

    if (!fields.empty())
    {
        JsonValue::Array fieldsArr;
        fieldsArr.reserve(fields.size());
        for (const auto& [name, value] : fields)
        {
            if (name.empty() || value.empty())
                continue;
            JsonValue f = JsonValue::MakeObject();
            f.Set("name", name);
            f.Set("value", value);
            f.Set("inline", true);
            fieldsArr.push_back(std::move(f));
        }
        if (!fieldsArr.empty())
            embed.Set("fields", JsonValue(std::move(fieldsArr)));
    }

    const std::string footerText = !m_config->general.server_name_override.empty()
        ? TextFormatter::FormatPanorama(m_config->general.server_name_override, 128)
        : std::string("S2M AdvertSystem");
    if (!footerText.empty())
    {
        JsonValue footer = JsonValue::MakeObject();
        footer.Set("text", footerText);
        embed.Set("footer", std::move(footer));
    }

    const std::string ts = FormatIso8601UtcNow();
    if (!ts.empty())
        embed.Set("timestamp", ts);

    JsonValue root = JsonValue::MakeObject();
    if (!m_config->discord.bot_username.empty())
        root.Set("username", m_config->discord.bot_username);
    if (!m_config->discord.avatar_url.empty())
        root.Set("avatar_url", m_config->discord.avatar_url);

    JsonValue::Array embeds;
    embeds.push_back(std::move(embed));
    root.Set("embeds", JsonValue(std::move(embeds)));

    return PostDiscordWebhook(root);
}

bool ExternalService::PostDiscordWebhook(const JsonValue& payload) const
{
    if (!CanPostDiscord())
        return false;

    const std::string& url = m_config->discord.webhook_url;
    if (!StartsWithHttpScheme(url))
    {
        if (g_pSource2ModAPI)
            SOURCE2MOD_LOG("[AdvertSystem] Invalid Discord webhook_url scheme (expected http/https)\n");
        return false;
    }

    const std::string body = MiniJson::Stringify(payload, false);
    const std::vector<Source2ModHTTPHeader> headers = {
        Source2ModHTTPHeader("Content-Type", "application/json")
    };

    const bool debugLog = m_config->general.debug || m_config->general.log_to_console;
    g_pSource2ModHTTP->Post(
        url.c_str(),
        body.c_str(),
        [debugLog](const Source2ModHTTPResponse& resp) {
            if (!resp.m_bSuccess || resp.m_nStatusCode < 200 || resp.m_nStatusCode >= 300)
            {
                if (g_pSource2ModAPI)
                {
                    SOURCE2MOD_LOG(
                        "[AdvertSystem] Discord webhook HTTP failure (success=%d, status=%d, body=%s)\n",
                        resp.m_bSuccess ? 1 : 0,
                        resp.m_nStatusCode,
                        resp.m_sBody.c_str());
                }
            }
            else if (debugLog && g_pSource2ModAPI)
            {
                SOURCE2MOD_LOG("[AdvertSystem] Discord webhook delivered (status=%d)\n", resp.m_nStatusCode);
            }
        },
        &headers);

    return true;
}

} // namespace s2m_advertsystem
