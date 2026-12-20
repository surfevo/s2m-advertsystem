#include "ui/hud_bridge.h"

#include "core/text_formatter.h"

#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModClients.h>
#include <source2mod/ISource2ModPaths.h>
#include <source2mod/ISource2ModScheduler.h>
#include <source2mod/ISource2ModTranslations.h>
#include <source2mod/sdk/schema/classes/CCSPlayerController.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

namespace fs = std::filesystem;

SOURCE2MOD_GLOBALVARS();

namespace s2m_advertsystem
{
namespace
{

struct ChatColorByte
{
    std::string_view lower_token;
    char byte;
};

inline constexpr std::array<ChatColorByte, 26> kChatColorBytes = {{
    {"default", '\x01'},
    {"/", '\x01'},
    {"white", '\x01'},
    {"darkred", '\x02'},
    {"lightpurple", '\x03'},
    {"team", '\x03'},
    {"green", '\x04'},
    {"olive", '\x05'},
    {"lightgreen", '\x05'},
    {"lime", '\x06'},
    {"red", '\x07'},
    {"grey", '\x08'},
    {"gray", '\x08'},
    {"yellow", '\x09'},
    {"lightyellow", '\x09'},
    {"silver", '\x0A'},
    {"bluegrey", '\x0A'},
    {"lightblue", '\x0B'},
    {"blue", '\x0B'},
    {"darkblue", '\x0C'},
    {"purple", '\x0E'},
    {"magenta", '\x0E'},
    {"orchid", '\x0E'},
    {"lightred", '\x0F'},
    {"gold", '\x10'},
    {"orange", '\x10'},
}};

std::string ToLowerAscii(std::string_view input)
{
    std::string out;
    out.reserve(input.size());
    for (unsigned char ch : input)
    {
        if (ch >= 'A' && ch <= 'Z')
            out.push_back(static_cast<char>(ch - 'A' + 'a'));
        else
            out.push_back(static_cast<char>(ch));
    }
    return out;
}

bool LookupChatColorByte(std::string_view innerToken, char& outByte)
{
    if (innerToken.empty())
        return false;

    const std::string lower = ToLowerAscii(innerToken);
    for (const auto& entry : kChatColorBytes)
    {
        if (lower == entry.lower_token)
        {
            outByte = entry.byte;
            return true;
        }
    }
    return false;
}

std::string_view ToneToChatTag(Tone tone)
{
    switch (tone)
    {
    case Tone::Neutral:
        return "[grey]";
    case Tone::Info:
        return "[lightblue]";
    case Tone::Ok:
        return "[lime]";
    case Tone::Warn:
        return "[yellow]";
    case Tone::Danger:
        return "[red]";
    case Tone::Accent:
        return "[blue]";
    case Tone::Gold:
        return "[gold]";
    }
    return "[default]";
}

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
HudColor ToHudColor(Tone tone)
{
    switch (tone)
    {
    case Tone::Neutral:
        return HudColor::Grey;
    case Tone::Info:
        return HudColor::Cyan;
    case Tone::Ok:
        return HudColor::Green;
    case Tone::Warn:
        return HudColor::Yellow;
    case Tone::Danger:
        return HudColor::Red;
    case Tone::Accent:
        return HudColor::Blue;
    case Tone::Gold:
        return HudColor::Gold;
    }
    return HudColor::White;
}

HudToastStyle ToHudToastStyle(Tone tone)
{
    switch (tone)
    {
    case Tone::Neutral:
        return HudToastStyle::Neutral;
    case Tone::Info:
    case Tone::Accent:
        return HudToastStyle::Info;
    case Tone::Ok:
        return HudToastStyle::Success;
    case Tone::Warn:
    case Tone::Gold:
        return HudToastStyle::Warning;
    case Tone::Danger:
        return HudToastStyle::Danger;
    }
    return HudToastStyle::Info;
}

HudMenuPosition ToHudMenuPosition(MenuPosition pos)
{
    switch (pos)
    {
    case MenuPosition::Left:
        return HudMenuPosition::Left;
    case MenuPosition::Center:
        return HudMenuPosition::Center;
    case MenuPosition::Right:
        return HudMenuPosition::Right;
    }
    return HudMenuPosition::Left;
}
#endif

bool ReadWholeFile(const fs::path& p, std::string& out)
{
    std::error_code ec;
    if (!fs::exists(p, ec) || !fs::is_regular_file(p, ec))
        return false;

    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open())
        return false;

    std::ostringstream ss;
    ss << ifs.rdbuf();
    out = ss.str();
    return !out.empty();
}

std::string SanitizeCenterHtml(const std::string& s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s)
    {
        if (c == '<')
            out += '(';
        else if (c == '>')
            out += ')';
        else if (c == '&')
            out += '+';
        else if (c == '\n')
            out += " - ";
        else if (c != '\r')
            out.push_back(c);
    }
    return out;
}

CCSPlayerController* ResolveHumanController(int slot)
{
    if (slot < 0 || slot >= SlotArbitrator::kMaxSlots)
        return nullptr;
    CCSPlayerController* p = CBasePlayerController::FromSlot(slot);
    if (!p || p->IsBot() || !p->IsConnected())
        return nullptr;
    return p;
}

int64_t MonotonicNowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

int64_t ResolveNowMs(int64_t nowMs)
{
    return nowMs > 0 ? nowMs : MonotonicNowMs();
}

int64_t ComputeExpiresAtMs(float sec, int64_t nowMs)
{
    if (sec <= 0.0f)
        return 0;
    return ResolveNowMs(nowMs) + static_cast<int64_t>(sec * 1000.0f);
}

std::string FormatIndexedArgs(std::string_view tmpl, const std::vector<std::string>& args)
{
    std::string out(tmpl);
    for (size_t i = 0; i < args.size(); ++i)
    {
        const std::string token = "{" + std::to_string(i + 1) + "}";
        size_t pos = 0;
        while ((pos = out.find(token, pos)) != std::string::npos)
        {
            out.replace(pos, token.size(), args[i]);
            pos += args[i].size();
        }
    }
    return out;
}

SlotHudPayload BuildStatsPayload(
    const std::string& title,
    const std::vector<SlotHudRow>& rows,
    Tone tone,
    float bar,
    const std::string& footLeftLabel,
    const std::string& footLeftValue,
    const std::string& footRightLabel,
    const std::string& footRightValue)
{
    SlotHudPayload payload;
    payload.kind = HudSlotKind::Stats;
    payload.title = TextFormatter::FormatPanorama(title, 64);
    payload.tone = tone;
    payload.bar = bar;
    payload.bar_tone = (bar >= 0.0f) ? tone : Tone::Ok;
    payload.foot_left_label = TextFormatter::FormatPanorama(footLeftLabel, 32);
    payload.foot_left_value = TextFormatter::FormatPanorama(footLeftValue, 32);
    payload.foot_right_label = TextFormatter::FormatPanorama(footRightLabel, 32);
    payload.foot_right_value = TextFormatter::FormatPanorama(footRightValue, 32);

    const size_t maxRows = std::min<size_t>(rows.size(), 5);
    payload.rows.reserve(maxRows);
    for (size_t i = 0; i < maxRows; ++i)
    {
        SlotHudRow r = rows[i];
        r.label = TextFormatter::FormatPanorama(r.label, 48);
        r.sub = TextFormatter::FormatPanorama(r.sub, 64);
        r.value = TextFormatter::FormatPanorama(r.value, 48);
        payload.rows.push_back(std::move(r));
    }
    return payload;
}

std::unique_ptr<CenterHtmlMenu> MakeCenterHtmlMenu(
    const std::string& title,
    int itemsPerPage = 6,
    PostSelectAction postSelect = PostSelectAction::Nothing,
    bool exitButton = true,
    int timeoutSec = 0)
{
    auto menu = std::make_unique<CenterHtmlMenu>(title);
    menu->TitleColor = "yellow";
    menu->EnabledColor = "green";
    menu->DisabledColor = "grey";
    menu->CloseColor = "red";
    menu->SetItemsPerPage(itemsPerPage);
    menu->SetPostSelectAction(postSelect);
    menu->SetExitButton(exitButton);
    menu->SetTimeout(timeoutSec);
    return menu;
}

} // namespace

void HudBridge::Initialize(const AdvertConfig* config, PersistentStore* store)
{
    m_config = config;
    m_store = store;
}

void HudBridge::Load()
{
    LoadTranslations();
    AcquireCustomhud();
}

void HudBridge::Unload()
{
    if (g_pSource2ModMenus)
    {
        std::vector<int> activeSlots;
        activeSlots.reserve(m_activeMenus.size());
        for (const auto& [slot, active] : m_activeMenus)
        {
            (void)active;
            activeSlots.push_back(slot);
        }

        for (int slot : activeSlots)
        {
            if (CCSPlayerController* p = CBasePlayerController::FromSlot(slot))
                g_pSource2ModMenus->CloseActiveMenu(p);
        }
    }

    m_activeMenus.clear();
    m_retiredMenus.clear();
    m_retiredPrev.clear();
    m_arbitrator.ResetAll();
    m_customhud = nullptr;
    m_customhudPluginId = -1;
}

void HudBridge::OnAllPluginsLoaded()
{
    AcquireCustomhud();
}

void HudBridge::OnPluginLoad(PluginId /*id*/, const char* /*name*/)
{
    if (!m_customhud)
        AcquireCustomhud();
}

void HudBridge::OnPluginUnload(PluginId id)
{
    if (m_customhud && id == m_customhudPluginId)
    {
        m_customhud = nullptr;
        m_customhudPluginId = -1;
        m_arbitrator.ResetAll();
    }
}

void HudBridge::OnClientDisconnected(int slot)
{
    if (auto it = m_activeMenus.find(slot); it != m_activeMenus.end())
    {
        m_retiredMenus.push_back(std::move(it->second.owned));
        m_activeMenus.erase(it);
    }
    m_arbitrator.OnPlayerOptOutOrDisconnect(slot);
}

void HudBridge::OnPlayerOptOut(int slot)
{
    HideAllHud(slot);
}

void HudBridge::OnTick()
{
    m_retiredPrev.clear();
    if (!m_retiredMenus.empty())
    {
        m_retiredPrev = std::move(m_retiredMenus);
        m_retiredMenus.clear();
    }
}

void HudBridge::TickSlotExpirations(int64_t nowMs)
{
    const int64_t effectiveNow = ResolveNowMs(nowMs);
    std::vector<std::pair<int, SlotHudPayload>> restores;
    std::vector<std::pair<int, HudSlotKind>> clears;
    m_arbitrator.TickExpirations(effectiveNow, restores, clears);

    for (const auto& [slot, payload] : restores)
    {
        if (IsHudEnabledForPlayer(slot) && ResolveHumanController(slot))
            RenderPayload(slot, payload);
        else
            HideRawSlot(slot, payload.kind);
    }

    for (const auto& [slot, kind] : clears)
        HideRawSlot(slot, kind);
}

void HudBridge::AcquireCustomhud()
{
#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (!g_pSource2ModAPI)
        return;

    int ret = SOURCE2MOD_IFACE_FAILED;
    PluginId ownerId = -1;
    ICustomhudManager* iface = nullptr;
    GET_SOURCE2MOD_IFACE(iface, ICustomhudManager, CUSTOMHUD_MANAGER_INTERFACE_VERSION, ret, &ownerId);
    if (ret == SOURCE2MOD_IFACE_OK && iface)
    {
        m_customhud = iface;
        m_customhudPluginId = ownerId;
    }
#endif
}

void HudBridge::LoadTranslations()
{
    if (!g_pSource2ModTranslations || !g_pSource2ModPaths)
        return;

    std::vector<fs::path> candidates;
    if (const char* rootDir = SOURCE2MOD_ROOT_DIR())
        candidates.push_back(fs::path(rootDir) / "translations" / "s2m-advertsystem.phrases.json");
    if (const char* cfgDir = PLUGIN_CONFIG_DIR())
        candidates.push_back(fs::path(cfgDir) / "translations" / "s2m-advertsystem.phrases.json");
    if (const char* plDir = SOURCE2MOD_PLUGINS_DIR())
        candidates.push_back(fs::path(plDir) / "translations" / "s2m-advertsystem.phrases.json");

    for (const auto& path : candidates)
    {
        std::string json;
        if (!ReadWholeFile(path, json))
            continue;

        char err[256]{};
        if (g_pSource2ModTranslations->LoadPhrasesJson(json.c_str(), err, sizeof(err)))
            return;

        if (g_pSource2ModAPI)
            SOURCE2MOD_LOG("Phrase JSON load warning (%s): %s\n", path.string().c_str(), err);
    }
}

uint64_t HudBridge::ResolveSteamId(int slot) const
{
    if (slot < 0 || slot >= SlotArbitrator::kMaxSlots)
        return 0;

    if (CCSPlayerController* p = CBasePlayerController::FromSlot(slot))
    {
        if (const uint64_t sid = p->GetSteamID(); sid != 0)
            return sid;
    }

    if (g_pSource2ModClients)
    {
        const std::string sidStr = g_pSource2ModClients->GetAuthId(CPlayerSlot(slot), SOURCE2MOD_AUTHID_STEAMID64, false);
        if (!sidStr.empty())
            return std::strtoull(sidStr.c_str(), nullptr, 10);
    }
    return 0;
}

bool HudBridge::HasCustomhud() const noexcept
{
    return m_customhud != nullptr;
}

bool HudBridge::IsHudEnabledForPlayer(int slot) const
{
    if (!m_config || !m_config->hud.prefer_custom_hud || m_customhud == nullptr)
        return false;
    if (slot < 0 || slot >= SlotArbitrator::kMaxSlots)
        return false;

    if (m_store)
    {
        const uint64_t steamId = ResolveSteamId(slot);
        if (!m_store->IsHudEnabled(steamId))
            return false;
    }
    return true;
}

bool HudBridge::IsAnyMenuOpen(int slot) const
{
    CCSPlayerController* p = ResolveHumanController(slot);
    if (!p)
        return false;

    if (g_pSource2ModMenus &&
        (g_pSource2ModMenus->GetOpenMenu(p) != nullptr ||
         g_pSource2ModMenus->GetActiveMenu(p) != nullptr))
    {
        return true;
    }

    return m_activeMenus.find(slot) != m_activeMenus.end();
}

bool HudBridge::AllowChatFallback() const noexcept
{
    return !m_config || m_config->hud.fallback_to_chat_when_hud_hidden;
}

int HudBridge::ResolveLanguageOverrideIndex(int slot) const
{
    if (!g_pSource2ModTranslations || slot < 0 || !m_store)
        return -1;

    const uint64_t steamId = ResolveSteamId(slot);
    const PlayerPersistentProfile* prof = m_store->FindPlayer(steamId);
    if (!prof || prof->language_override.empty())
        return -1;

    return g_pSource2ModTranslations->FindLanguage(prof->language_override.c_str());
}

std::string HudBridge::Translate(int slot, const char* key) const
{
    if (!key)
        return {};

    if (g_pSource2ModTranslations)
    {
        char buf[512]{};
        const int langIdx = ResolveLanguageOverrideIndex(slot);
        if (langIdx >= 0)
        {
            g_pSource2ModTranslations->TranslateLanguage(key, langIdx, buf, sizeof(buf));
            if (buf[0] != '\0')
                return std::string(buf);
        }

        const CPlayerSlot target = (slot >= 0) ? CPlayerSlot(slot) : SOURCE2MOD_LANG_SERVER;
        g_pSource2ModTranslations->Translate(key, target, buf, sizeof(buf));
        if (buf[0] != '\0')
            return std::string(buf);
    }

    return std::string(key);
}

std::string HudBridge::TranslateOrDefault(int slot, const char* key, const char* fallback) const
{
    if (g_pSource2ModTranslations && key && g_pSource2ModTranslations->PhraseExists(key))
    {
        std::string text = Translate(slot, key);
        if (!text.empty() && text != key)
            return text;
    }
    return fallback ? std::string(fallback) : std::string();
}

std::string HudBridge::Format(int slot, const char* key, const std::vector<std::string>& args) const
{
    if (!key)
        return {};

    if (g_pSource2ModTranslations)
    {
        const int langIdx = ResolveLanguageOverrideIndex(slot);
        if (langIdx >= 0)
        {
            char tmplBuf[1024]{};
            g_pSource2ModTranslations->TranslateLanguage(key, langIdx, tmplBuf, sizeof(tmplBuf));
            if (tmplBuf[0] != '\0')
                return FormatIndexedArgs(tmplBuf, args);
        }

        std::vector<const char*> ptrs;
        ptrs.reserve(args.size());
        for (const auto& a : args)
            ptrs.push_back(a.c_str());

        char buf[1024]{};
        const CPlayerSlot target = (slot >= 0) ? CPlayerSlot(slot) : SOURCE2MOD_LANG_SERVER;
        g_pSource2ModTranslations->FormatPhrase(
            key,
            target,
            ptrs.empty() ? nullptr : ptrs.data(),
            static_cast<int>(ptrs.size()),
            buf,
            sizeof(buf));
        if (buf[0] != '\0')
            return std::string(buf);
    }

    std::string out(key);
    for (const auto& a : args)
    {
        out += " | ";
        out += a;
    }
    return out;
}

std::string HudBridge::FormatChatColors(std::string_view formattedChat)
{
    std::string out;
    out.reserve(formattedChat.size() + 2);

    size_t i = 0;
    while (i < formattedChat.size())
    {
        if (formattedChat[i] == '[')
        {
            size_t scan = i + 1;
            size_t closePos = std::string_view::npos;
            while (scan < formattedChat.size())
            {
                if (formattedChat[scan] == '[')
                    break;
                if (formattedChat[scan] == ']')
                {
                    closePos = scan;
                    break;
                }
                ++scan;
            }

            if (closePos != std::string_view::npos)
            {
                char colorByte = '\0';
                const std::string_view inner = formattedChat.substr(i + 1, closePos - i - 1);
                if (LookupChatColorByte(inner, colorByte))
                {
                    out.push_back(colorByte);
                    i = closePos + 1;
                    continue;
                }
            }
        }

        out.push_back(formattedChat[i]);
        ++i;
    }

    // CS2 ignores a leading color byte unless preceded by a space or \x01.
    if (!out.empty())
    {
        const unsigned char first = static_cast<unsigned char>(out[0]);
        if (first >= 0x02u && first <= 0x10u)
            out.insert(out.begin(), ' ');
    }

    return out;
}

std::string HudBridge::BuildPrefixedChat(std::string_view message) const
{
    const bool usePrefix = m_config && m_config->general.enable_prefix;
    const std::string_view prefix = m_config ? std::string_view(m_config->general.prefix) : std::string_view{};
    return TextFormatter::FormatChat(message, usePrefix, prefix);
}

void HudBridge::SendChat(int slot, const std::string& formattedChat) const
{
    if (!g_pSource2ModClients || formattedChat.empty())
        return;

    if (!ResolveHumanController(slot))
        return;

    const std::string encoded = FormatChatColors(formattedChat);
    if (!encoded.empty())
        g_pSource2ModClients->PrintToChat(CPlayerSlot(slot), encoded.c_str());
}

void HudBridge::BroadcastChat(const std::string& formattedChat) const
{
    if (!g_pSource2ModClients || formattedChat.empty())
        return;

    CGlobalVars* gv = g_pSource2ModAPI ? g_pSource2ModAPI->GetGlobalVars() : nullptr;
    const int maxClients = gv ? std::min(gv->maxClients, SlotArbitrator::kMaxSlots) : SlotArbitrator::kMaxSlots;
    for (int slot = 0; slot < maxClients; ++slot)
        SendChat(slot, formattedChat);
}

void HudBridge::ShowToast(
    int slot,
    Tone tone,
    const std::string& title,
    const std::string& text,
    float sec,
    bool fallbackChat) const
{
    if (!ResolveHumanController(slot))
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (IsHudEnabledForPlayer(slot) && m_customhud)
    {
        const std::string cleanTitle = TextFormatter::FormatPanorama(title, 64);
        const std::string cleanText = TextFormatter::FormatPanorama(text, 160);
        m_customhud->ShowToast(CPlayerSlot(slot), ToHudToastStyle(tone), cleanTitle.c_str(), cleanText.c_str(), sec);
        return;
    }
#else
    (void)sec;
#endif

    if (fallbackChat && AllowChatFallback())
    {
        std::string raw;
        if (!title.empty() && !text.empty())
            raw = std::string(ToneToChatTag(tone)) + title + "[default]: " + text;
        else if (!title.empty())
            raw = std::string(ToneToChatTag(tone)) + title + "[default]";
        else
            raw = text;

        SendChat(slot, BuildPrefixedChat(raw));
    }
}

void HudBridge::ShowPill(
    int slot,
    Tone tone,
    const std::string& badge,
    const std::string& title,
    const std::string& body,
    float sec,
    int64_t nowMs,
    const std::string& ownerKey)
{
    if (!ResolveHumanController(slot))
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (IsHudEnabledForPlayer(slot) && m_customhud)
    {
        SlotHudPayload payload;
        payload.kind = HudSlotKind::Card;
        payload.tag = TextFormatter::FormatPanorama(badge, 32);
        payload.title = TextFormatter::FormatPanorama(title, 64);
        payload.subtitle = TextFormatter::FormatPanorama(body, 128);
        payload.tone = tone;

        const int64_t expiresAtMs = ComputeExpiresAtMs(sec, nowMs);
        m_arbitrator.PushTransient(slot, HudSlotKind::Card, ownerKey, payload, expiresAtMs);
        RenderPayload(slot, payload);
        return;
    }
#else
    (void)sec;
    (void)nowMs;
    (void)ownerKey;
#endif

    if (AllowChatFallback())
    {
        std::string raw;
        if (!badge.empty())
            raw = std::string(ToneToChatTag(tone)) + "[" + badge + "][default] ";
        raw += title;
        if (!body.empty())
        {
            if (!title.empty())
                raw += " - ";
            raw += body;
        }
        SendChat(slot, BuildPrefixedChat(raw));
    }
}

void HudBridge::ShowAnnounce(
    int slot,
    Tone tone,
    const std::string& title,
    const std::string& subtitle,
    float sec,
    bool useReveal) const
{
    if (!ResolveHumanController(slot))
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (IsHudEnabledForPlayer(slot) && m_customhud)
    {
        const std::string cleanTitle = TextFormatter::FormatPanorama(title, 64);
        const std::string cleanSub = TextFormatter::FormatPanorama(subtitle, 160);
        const HudColor col = ToHudColor(tone);

        if (useReveal)
        {
            HudReveal reveal{};
            reveal.title = cleanTitle.c_str();
            reveal.sub = cleanSub.empty() ? nullptr : cleanSub.c_str();
            reveal.color = col;
            reveal.seconds = sec;
            m_customhud->ShowReveal(CPlayerSlot(slot), reveal);
        }
        else
        {
            m_customhud->ShowAnnounce(CPlayerSlot(slot), cleanTitle.c_str(), cleanSub.c_str(), sec, col);
        }
        return;
    }
#else
    (void)sec;
    (void)useReveal;
#endif

    if (AllowChatFallback())
    {
        if (!title.empty())
            SendChat(slot, BuildPrefixedChat(std::string(ToneToChatTag(tone)) + title + "[default]"));
        if (!subtitle.empty())
            SendChat(slot, BuildPrefixedChat(subtitle));
    }
}

void HudBridge::ShowTimer(int slot, const std::string& tag, const std::string& timeStr, const std::string& sub, Tone tone) const
{
    if (!ResolveHumanController(slot))
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (IsHudEnabledForPlayer(slot) && m_customhud)
    {
        const std::string cleanTag = TextFormatter::FormatPanorama(tag, 32);
        const std::string cleanTime = TextFormatter::FormatPanorama(timeStr, 32);
        const std::string cleanSub = TextFormatter::FormatPanorama(sub, 96);
        m_customhud->ShowTimer(CPlayerSlot(slot), cleanTag.c_str(), cleanTime.c_str(), cleanSub.c_str(), ToHudColor(tone));
        return;
    }
#else
    (void)tone;
#endif

    if (g_pSource2ModClients && AllowChatFallback())
    {
        const std::string cleanTag = TextFormatter::FormatPanorama(tag, 32);
        const std::string cleanTime = TextFormatter::FormatPanorama(timeStr, 32);
        const std::string cleanSub = TextFormatter::FormatPanorama(sub, 96);
        std::string msg = cleanTag.empty() ? cleanTime : (cleanTag + " " + cleanTime);
        if (!cleanSub.empty())
        {
            msg += '\n';
            msg += cleanSub;
        }
        g_pSource2ModClients->PrintToCenter(CPlayerSlot(slot), msg.c_str());
    }
}

void HudBridge::HideTimer(int slot) const
{
    if (slot < 0 || slot >= SlotArbitrator::kMaxSlots)
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (m_customhud)
        m_customhud->HideTimer(CPlayerSlot(slot));
#endif
}

void HudBridge::ShowCountdown(int slot, const std::string& text, float sec, Tone tone) const
{
    if (!ResolveHumanController(slot))
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (IsHudEnabledForPlayer(slot) && m_customhud)
    {
        const std::string cleanText = TextFormatter::FormatPanorama(text, 32);
        m_customhud->ShowCountdown(CPlayerSlot(slot), cleanText.c_str(), sec, ToHudColor(tone));
        return;
    }
#else
    (void)sec;
    (void)tone;
#endif

    if (g_pSource2ModClients && AllowChatFallback())
    {
        const std::string cleanText = TextFormatter::FormatPanorama(text, 64);
        g_pSource2ModClients->PrintToCenterAlert(CPlayerSlot(slot), cleanText.c_str());
    }
}

void HudBridge::HideCountdown(int slot) const
{
    if (slot < 0 || slot >= SlotArbitrator::kMaxSlots)
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (m_customhud)
        m_customhud->HideCountdown(CPlayerSlot(slot));
#endif
}

void HudBridge::ShowPromptHint(int slot, const std::string& key, const std::string& text, float progress) const
{
    if (!ResolveHumanController(slot))
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (IsHudEnabledForPlayer(slot) && m_customhud)
    {
        const std::string cleanKey = TextFormatter::FormatPanorama(key, 16);
        const std::string cleanText = TextFormatter::FormatPanorama(text, 96);
        m_customhud->ShowPrompt(CPlayerSlot(slot), cleanKey.c_str(), cleanText.c_str(), progress);
        return;
    }
#else
    (void)progress;
#endif

    if (g_pSource2ModClients && AllowChatFallback() && !IsAnyMenuOpen(slot))
    {
        const std::string cleanKey = TextFormatter::FormatPanorama(key, 16);
        const std::string cleanText = TextFormatter::FormatPanorama(text, 96);
        const std::string html = SanitizeCenterHtml(cleanKey.empty() ? cleanText : ("[" + cleanKey + "] " + cleanText));
        g_pSource2ModClients->PrintToCenterHtml(CPlayerSlot(slot), html.c_str(), 4, false);
    }
}

void HudBridge::HidePromptHint(int slot) const
{
    if (slot < 0 || slot >= SlotArbitrator::kMaxSlots)
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (m_customhud)
        m_customhud->HidePrompt(CPlayerSlot(slot));
#endif
}

void HudBridge::ShowBrandCorner(
    int slot,
    const std::string& tag,
    const std::string& title,
    const std::string& subtitle,
    Tone tone)
{
    if (!ResolveHumanController(slot) || !IsHudEnabledForPlayer(slot) || !m_customhud)
        return;

    SlotHudPayload payload;
    payload.kind = HudSlotKind::Card;
    payload.tag = TextFormatter::FormatPanorama(tag, 32);
    payload.title = TextFormatter::FormatPanorama(title, 64);
    payload.subtitle = TextFormatter::FormatPanorama(subtitle, 128);
    payload.tone = tone;

    if (m_arbitrator.SetPersistent(slot, HudSlotKind::Card, payload))
        RenderPayload(slot, payload);
}

void HudBridge::ShowMetric(
    int slot,
    const std::string& title,
    const std::vector<SlotHudRow>& rows,
    Tone tone,
    float bar,
    const std::string& footLeftLabel,
    const std::string& footLeftValue,
    const std::string& footRightLabel,
    const std::string& footRightValue)
{
    if (!ResolveHumanController(slot) || !IsHudEnabledForPlayer(slot) || !m_customhud)
        return;

    SlotHudPayload payload = BuildStatsPayload(
        title, rows, tone, bar, footLeftLabel, footLeftValue, footRightLabel, footRightValue);

    if (m_arbitrator.SetPersistent(slot, HudSlotKind::Stats, payload))
        RenderPayload(slot, payload);
}

void HudBridge::ShowKeyHints(
    int slot,
    const std::string& title,
    const std::vector<KeyHintItem>& items,
    Tone tone,
    const std::string& tag,
    const std::string& footer)
{
    if (!ResolveHumanController(slot) || !IsHudEnabledForPlayer(slot) || !m_customhud)
        return;

    SlotHudPayload payload;
    payload.kind = HudSlotKind::Tracker;
    payload.title = TextFormatter::FormatPanorama(title, 48);
    payload.tag = TextFormatter::FormatPanorama(tag, 24);
    payload.footer = TextFormatter::FormatPanorama(footer, 64);
    payload.tone = tone;

    const size_t count = std::min<size_t>(items.size(), 4);
    payload.rows.reserve(count);
    for (size_t i = 0; i < count; ++i)
    {
        SlotHudRow row;
        row.label = TextFormatter::FormatPanorama(items[i].key, 24);
        row.value = TextFormatter::FormatPanorama(items[i].label, 48);
        payload.rows.push_back(std::move(row));
    }

    if (m_arbitrator.SetPersistent(slot, HudSlotKind::Tracker, payload))
        RenderPayload(slot, payload);
}

void HudBridge::ShowSummary(
    int slot,
    const std::string& title,
    const std::vector<SlotHudRow>& rows,
    Tone tone,
    float sec,
    int64_t nowMs,
    float bar,
    const std::string& footLeftLabel,
    const std::string& footLeftValue,
    const std::string& footRightLabel,
    const std::string& footRightValue,
    const std::string& ownerKey)
{
    if (!ResolveHumanController(slot))
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (IsHudEnabledForPlayer(slot) && m_customhud)
    {
        SlotHudPayload payload = BuildStatsPayload(
            title, rows, tone, bar, footLeftLabel, footLeftValue, footRightLabel, footRightValue);
        const int64_t expiresAtMs = ComputeExpiresAtMs(sec, nowMs);
        m_arbitrator.PushTransient(slot, HudSlotKind::Stats, ownerKey, payload, expiresAtMs);
        RenderPayload(slot, payload);
        return;
    }
#else
    (void)sec;
    (void)nowMs;
    (void)bar;
    (void)footLeftLabel;
    (void)footLeftValue;
    (void)footRightLabel;
    (void)footRightValue;
    (void)ownerKey;
#endif

    if (AllowChatFallback())
    {
        std::string raw = std::string(ToneToChatTag(tone)) + title + "[default]";
        for (const auto& row : rows)
        {
            if (row.label.empty())
                continue;
            raw += " | " + row.label;
            if (!row.value.empty())
                raw += ": " + row.value;
        }
        SendChat(slot, BuildPrefixedChat(raw));
    }
}

void HudBridge::ShowPollTracker(
    int slot,
    const std::string& title,
    const std::string& tag,
    const std::vector<SlotHudRow>& rows,
    const std::string& footer,
    Tone tone,
    float durationSec,
    int64_t nowMs,
    const std::string& ownerKey)
{
    if (!ResolveHumanController(slot) || !IsHudEnabledForPlayer(slot) || !m_customhud)
        return;

    SlotHudPayload payload;
    payload.kind = HudSlotKind::Tracker;
    payload.title = TextFormatter::FormatPanorama(title, 64);
    payload.tag = TextFormatter::FormatPanorama(tag, 24);
    payload.footer = TextFormatter::FormatPanorama(footer, 64);
    payload.tone = tone;

    const size_t count = std::min<size_t>(rows.size(), 4);
    payload.rows.reserve(count);
    for (size_t i = 0; i < count; ++i)
    {
        SlotHudRow r = rows[i];
        r.label = TextFormatter::FormatPanorama(r.label, 48);
        r.sub = TextFormatter::FormatPanorama(r.sub, 64);
        r.value = TextFormatter::FormatPanorama(r.value, 32);
        payload.rows.push_back(std::move(r));
    }

    const int64_t expiresAtMs = ComputeExpiresAtMs(durationSec, nowMs);
    m_arbitrator.PushTransient(slot, HudSlotKind::Tracker, ownerKey, payload, expiresAtMs);
    RenderPayload(slot, payload);
}

void HudBridge::HidePollTracker(int slot, const std::string& ownerKey)
{
    std::optional<SlotHudPayload> restore;
    bool clear = false;
    if (!m_arbitrator.PopTransient(slot, HudSlotKind::Tracker, ownerKey, restore, clear))
        return;

    if (restore.has_value())
    {
        if (IsHudEnabledForPlayer(slot) && ResolveHumanController(slot))
            RenderPayload(slot, *restore);
        else
            HideRawSlot(slot, HudSlotKind::Tracker);
    }
    else if (clear)
    {
        HideRawSlot(slot, HudSlotKind::Tracker);
    }
}

void HudBridge::AddTickerFeed(int slot, Tone tone, const std::string& timeTag, const std::string& text, float sec) const
{
    if (!ResolveHumanController(slot) || !IsHudEnabledForPlayer(slot) || !m_customhud)
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    const std::string cleanTime = TextFormatter::FormatPanorama(timeTag, 16);
    const std::string cleanText = TextFormatter::FormatPanorama(text, 128);
    m_customhud->AddFeed(CPlayerSlot(slot), ToHudToastStyle(tone), cleanTime.c_str(), cleanText.c_str(), sec);
#else
    (void)tone;
    (void)timeTag;
    (void)text;
    (void)sec;
#endif
}

void HudBridge::ShowBottomTicker(int slot, const std::string& text, float sec, Tone tone) const
{
    if (!ResolveHumanController(slot) || !IsHudEnabledForPlayer(slot) || !m_customhud)
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    const std::string cleanText = TextFormatter::FormatPanorama(text, 140);
    HudTextStyle style{};
    style.color = ToHudColor(tone);
    style.size = HudSize::Small;
    m_customhud->ShowText(CPlayerSlot(slot), HudSlot::Bottom, cleanText.c_str(), sec, style);
#else
    (void)text;
    (void)sec;
    (void)tone;
#endif
}

void HudBridge::HideBottomTicker(int slot) const
{
    if (slot < 0 || slot >= SlotArbitrator::kMaxSlots)
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (m_customhud)
        m_customhud->HideText(CPlayerSlot(slot), HudSlot::Bottom);
#endif
}

void HudBridge::HideSlot(int slot, HudSlotKind kind)
{
    if (m_arbitrator.ClearPersistent(slot, kind))
        HideRawSlot(slot, kind);
}

void HudBridge::HideAllHud(int slot)
{
    m_arbitrator.OnPlayerOptOutOrDisconnect(slot);

    if (slot < 0 || slot >= SlotArbitrator::kMaxSlots)
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (m_customhud)
        m_customhud->HideAll(CPlayerSlot(slot));
#endif
}

void HudBridge::RenderPayload(int slot, const SlotHudPayload& payload) const
{
#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (!m_customhud || !IsHudEnabledForPlayer(slot) || !ResolveHumanController(slot))
        return;

    const CPlayerSlot ps(slot);
    switch (payload.kind)
    {
    case HudSlotKind::Card:
        m_customhud->ShowCard(
            ps,
            payload.tag.c_str(),
            payload.title.c_str(),
            payload.subtitle.c_str(),
            ToHudColor(payload.tone));
        break;

    case HudSlotKind::Stats:
    {
        HudStats stats{};
        stats.title = payload.title.c_str();
        stats.color = ToHudColor(payload.tone);
        stats.bar = payload.bar;
        stats.barColor = ToHudColor(payload.bar_tone);

        const int count = std::min<int>(static_cast<int>(payload.rows.size()), HudStats::kRows);
        for (int i = 0; i < count; ++i)
        {
            stats.rows[i].label = payload.rows[static_cast<size_t>(i)].label.c_str();
            stats.rows[i].value = payload.rows[static_cast<size_t>(i)].value.c_str();
            stats.rows[i].color = ToHudColor(payload.rows[static_cast<size_t>(i)].tone);
        }

        if (!payload.foot_left_label.empty())
        {
            stats.footLeftLabel = payload.foot_left_label.c_str();
            stats.footLeftValue = payload.foot_left_value.c_str();
            stats.footLeftColor = ToHudColor(payload.foot_left_tone);
        }
        if (!payload.foot_right_label.empty())
        {
            stats.footRightLabel = payload.foot_right_label.c_str();
            stats.footRightValue = payload.foot_right_value.c_str();
            stats.footRightColor = ToHudColor(payload.foot_right_tone);
        }

        m_customhud->ShowStats(ps, stats);
        break;
    }

    case HudSlotKind::Tracker:
    {
        HudTracker tracker{};
        tracker.title = payload.title.c_str();
        tracker.tag = payload.tag.empty() ? nullptr : payload.tag.c_str();
        tracker.footer = payload.footer.empty() ? nullptr : payload.footer.c_str();
        tracker.color = ToHudColor(payload.tone);

        const int count = std::min<int>(static_cast<int>(payload.rows.size()), HudTracker::kRows);
        for (int i = 0; i < count; ++i)
        {
            const SlotHudRow& row = payload.rows[static_cast<size_t>(i)];
            tracker.rows[i].title = row.label.c_str();
            tracker.rows[i].sub = row.sub.empty() ? nullptr : row.sub.c_str();
            tracker.rows[i].value = row.value.empty() ? nullptr : row.value.c_str();
            tracker.rows[i].progress = row.progress;
            tracker.rows[i].done = row.done;
        }

        m_customhud->ShowTracker(ps, tracker);
        break;
    }
    }
#else
    (void)slot;
    (void)payload;
#endif
}

void HudBridge::HideRawSlot(int slot, HudSlotKind kind) const
{
    if (slot < 0 || slot >= SlotArbitrator::kMaxSlots)
        return;

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (!m_customhud)
        return;

    const CPlayerSlot ps(slot);
    switch (kind)
    {
    case HudSlotKind::Card:
        m_customhud->HideCard(ps);
        break;
    case HudSlotKind::Stats:
        m_customhud->HideStats(ps);
        break;
    case HudSlotKind::Tracker:
        m_customhud->HideTracker(ps);
        break;
    }
#else
    (void)kind;
#endif
}

std::unique_ptr<IBaseMenu> HudBridge::CreateMenuInstance(int slot, const std::string& title, const MenuOptions& opts) const
{
#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    if (opts.use_hud_menu && IsHudEnabledForPlayer(slot) && m_customhud && g_pPluginAPI)
    {
        auto menu = std::make_unique<HudMenu>(title);
        menu->CaptureInput = opts.freeze_while_open;
        menu->CaptureWhenDead = opts.capture_when_dead;
        menu->DimBackground = opts.dim_background;
        menu->Grid = opts.grid;
        menu->Position = ToHudMenuPosition(opts.position);
        menu->PrevText = TranslateOrDefault(slot, "advert.menu.prev", "Prev");
        menu->NextText = TranslateOrDefault(slot, "advert.menu.next", "Next");
        menu->CloseText = TranslateOrDefault(slot, "advert.menu.close", "Close");
        menu->SetItemsPerPage(6);
        menu->SetPostSelectAction(PostSelectAction::Nothing);
        menu->SetExitButton(true);
        menu->SetTimeout(0);
        return menu;
    }
#endif
    (void)slot;
    (void)opts;
    return MakeCenterHtmlMenu(title);
}

IBaseMenu* HudBridge::MenuBuilder::AddPage(int slot, const HudBridge& bridge, const std::string& title, const MenuOptions& opts)
{
    auto m = bridge.CreateMenuInstance(slot, title, opts);
    IBaseMenu* raw = m.get();
    owned.push_back(std::move(m));
    if (!root)
        root = raw;
    return raw;
}

IBaseMenu* HudBridge::MenuBuilder::AddPage(int slot, const HudBridge& bridge, const std::string& title, bool freezeWhileOpen)
{
    MenuOptions opts;
    opts.freeze_while_open = freezeWhileOpen;
    return AddPage(slot, bridge, title, opts);
}

HudBridge::MenuBuilder HudBridge::BeginMenu(int slot, const std::string& title, const MenuOptions& opts) const
{
    MenuBuilder b;
    b.AddPage(slot, *this, title, opts);
    return b;
}

HudBridge::MenuBuilder HudBridge::BeginMenu(int slot, const std::string& title, bool freezeWhileOpen) const
{
    MenuOptions opts;
    opts.freeze_while_open = freezeWhileOpen;
    return BeginMenu(slot, title, opts);
}

void HudBridge::RetireMenuIfGeneration(int slot, uint64_t gen)
{
    auto it = m_activeMenus.find(slot);
    if (it != m_activeMenus.end() && it->second.generation == gen)
    {
        m_retiredMenus.push_back(std::move(it->second.owned));
        m_activeMenus.erase(it);
    }
}

void HudBridge::OpenMenuOrFallback(CCSPlayerController* player, MenuBuilder&& builder)
{
    if (!player || player->IsBot() || !player->IsConnected() || !builder.root)
        return;

    const int slot = player->GetSlot();
    if (auto it = m_activeMenus.find(slot); it != m_activeMenus.end())
    {
        m_retiredMenus.push_back(std::move(it->second.owned));
        m_activeMenus.erase(it);
    }

    const uint64_t gen = m_nextMenuGen++;
    IBaseMenu* root = builder.root;
    for (auto& ownedMenu : builder.owned)
    {
        if (auto* centerMenu = dynamic_cast<CenterHtmlMenu*>(ownedMenu.get()))
        {
            centerMenu->SetTitle(SanitizeCenterHtml(centerMenu->Title()));
            for (auto& opt : centerMenu->Options())
                opt.Text = SanitizeCenterHtml(opt.Text);
        }
    }

    auto customOnEnd = std::move(builder.on_end);
    auto endHandler = [this, slot, gen, customOnEnd](CCSPlayerController* p, MenuEndReason reason) {
        if (customOnEnd)
            customOnEnd(p, reason);

        RetireMenuIfGeneration(slot, gen);
    };
    root->SetEndHandler(endHandler);

    ActiveSlotMenu active;
    active.generation = gen;
    active.owned = std::move(builder.owned);
    m_activeMenus[slot] = std::move(active);

    auto openNow = [this, slot, gen, root, endHandler](CCSPlayerController* p) {
        auto it = m_activeMenus.find(slot);
        if (it == m_activeMenus.end() || it->second.generation != gen)
            return;

        if (!p || p->IsBot() || !p->IsConnected())
        {
            RetireMenuIfGeneration(slot, gen);
            return;
        }

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
        if (auto* hudMenu = dynamic_cast<HudMenu*>(root))
        {
            if (m_customhud && g_pPluginAPI && IsHudEnabledForPlayer(slot))
            {
                m_customhud->OpenMenu(g_pPluginAPI, CPlayerSlot(slot), hudMenu);
                return;
            }

            if (g_pSource2ModMenus)
            {
                std::unordered_map<IBaseMenu*, CenterHtmlMenu*> remap;
                std::vector<std::unique_ptr<IBaseMenu>> converted;
                converted.reserve(it->second.owned.size());

                for (const auto& srcPtr : it->second.owned)
                {
                    auto dst = MakeCenterHtmlMenu(
                        SanitizeCenterHtml(srcPtr->Title()),
                        srcPtr->GetItemsPerPage(),
                        srcPtr->GetPostSelectAction(),
                        srcPtr->GetExitButton(),
                        srcPtr->GetTimeout());
                    dst->Options() = srcPtr->Options();
                    for (auto& opt : dst->Options())
                        opt.Text = SanitizeCenterHtml(opt.Text);
                    remap[srcPtr.get()] = dst.get();
                    converted.push_back(std::move(dst));
                }

                for (auto& dstPtr : converted)
                {
                    for (auto& opt : dstPtr->Options())
                    {
                        if (opt.Submenu)
                        {
                            if (auto mapIt = remap.find(opt.Submenu); mapIt != remap.end())
                                opt.Submenu = mapIt->second;
                            else
                                opt.Submenu = nullptr;
                        }
                    }
                }

                CenterHtmlMenu* convertedRoot = nullptr;
                if (auto rootIt = remap.find(root); rootIt != remap.end())
                    convertedRoot = rootIt->second;

                if (convertedRoot)
                {
                    convertedRoot->SetEndHandler(endHandler);
                    m_retiredMenus.push_back(std::move(it->second.owned));
                    it->second.owned = std::move(converted);
                    g_pSource2ModMenus->OpenCenterHtmlMenu(p, convertedRoot);
                    return;
                }
            }

            RetireMenuIfGeneration(slot, gen);
            return;
        }
#endif
        if (auto* centerMenu = dynamic_cast<CenterHtmlMenu*>(root))
        {
            if (g_pSource2ModMenus)
            {
                g_pSource2ModMenus->OpenCenterHtmlMenu(p, centerMenu);
                return;
            }
        }

        RetireMenuIfGeneration(slot, gen);
    };

    if (g_pSource2ModScheduler)
    {
        CHandle<CCSPlayerController> hPlayer = player->GetHandle();
        g_pSource2ModScheduler->NextFrame([this, slot, gen, openNow, hPlayer]() {
            CCSPlayerController* p = hPlayer.Get();
            if (!p)
            {
                RetireMenuIfGeneration(slot, gen);
                return;
            }
            openNow(p);
        });
    }
    else
    {
        openNow(player);
    }
}

void HudBridge::OpenMenuOrFallback(int slot, MenuBuilder&& builder)
{
    if (CCSPlayerController* p = ResolveHumanController(slot))
        OpenMenuOrFallback(p, std::move(builder));
}

bool HudBridge::OpenAutoMenuOrDefer(CCSPlayerController* player, MenuBuilder&& builder, bool isAutoTriggered)
{
    if (!player || player->IsBot() || !player->IsConnected() || !builder.root)
        return false;

    const int slot = player->GetSlot();
    if (ShouldDeferAutoMenu(IsAnyMenuOpen(slot), isAutoTriggered))
        return false;

    OpenMenuOrFallback(player, std::move(builder));
    return true;
}

bool HudBridge::OpenAutoMenuOrDefer(int slot, MenuBuilder&& builder, bool isAutoTriggered)
{
    CCSPlayerController* p = ResolveHumanController(slot);
    if (!p)
        return false;
    return OpenAutoMenuOrDefer(p, std::move(builder), isAutoTriggered);
}

void HudBridge::ClosePlayerMenu(CCSPlayerController* player)
{
    if (!player)
        return;

    const int slot = player->GetSlot();
    if (auto it = m_activeMenus.find(slot); it != m_activeMenus.end())
    {
        m_retiredMenus.push_back(std::move(it->second.owned));
        m_activeMenus.erase(it);
    }

    if (!g_pSource2ModMenus)
        return;

    if (g_pSource2ModScheduler)
    {
        CHandle<CCSPlayerController> hPlayer = player->GetHandle();
        g_pSource2ModScheduler->NextFrame([hPlayer]() {
            if (CCSPlayerController* p = hPlayer.Get(); p && g_pSource2ModMenus)
                g_pSource2ModMenus->CloseActiveMenu(p);
        });
    }
    else
    {
        g_pSource2ModMenus->CloseActiveMenu(player);
    }
}

void HudBridge::ClosePlayerMenu(int slot)
{
    if (CCSPlayerController* p = ResolveHumanController(slot))
        ClosePlayerMenu(p);
}

} // namespace s2m_advertsystem
