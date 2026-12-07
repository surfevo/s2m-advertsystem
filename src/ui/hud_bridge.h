#pragma once

#include "core/advert_types.h"
#include "core/config_models.h"
#include "core/slot_arbitrator.h"
#include "storage/persistent_store.h"

#include <source2mod/ISource2ModMenus.h>
#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/ISource2ModTypes.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
#include <customhudmanager/ICustomhudManager.h>
#endif

class CCSPlayerController;

namespace s2m_advertsystem
{

/// Menu screen anchor mapped to HudMenuPosition when CustomhudManager is active.
enum class MenuPosition : uint8_t
{
    Left = 0,
    Center,
    Right
};

/// Options controlling menu presentation on HudMenu and CenterHtmlMenu fallback.
struct MenuOptions
{
    bool freeze_while_open = false;
    bool capture_when_dead = true;
    bool dim_background = false;
    bool grid = false;
    MenuPosition position = MenuPosition::Left;
    bool use_hud_menu = true;
};

/// Bridge over ICustomhudManager005, ISource2ModMenus, ISource2ModTranslations, and SlotArbitrator.
class HudBridge
{
public:
    struct MenuBuilder
    {
        IBaseMenu* root = nullptr;
        std::vector<std::unique_ptr<IBaseMenu>> owned;
        std::function<void(CCSPlayerController*, MenuEndReason)> on_end;

        IBaseMenu* AddPage(int slot, const HudBridge& bridge, const std::string& title, const MenuOptions& opts);
        IBaseMenu* AddPage(int slot, const HudBridge& bridge, const std::string& title, bool freezeWhileOpen = false);
    };

    void Initialize(const AdvertConfig* config, PersistentStore* store = nullptr);
    void Load();
    void Unload();

    void OnAllPluginsLoaded();
    void OnPluginLoad(PluginId id, const char* name);
    void OnPluginUnload(PluginId id);
    void OnClientDisconnected(int slot);
    void OnPlayerOptOut(int slot);
    void OnTick(); // Safely retires closed menus outside option callbacks
    void TickSlotExpirations(int64_t nowMs = 0);

    bool HasCustomhud() const noexcept;
    bool IsHudEnabledForPlayer(int slot) const;
    bool IsAnyMenuOpen(int slot) const;

    SlotArbitrator& Arbitrator() noexcept { return m_arbitrator; }
    const SlotArbitrator& Arbitrator() const noexcept { return m_arbitrator; }

    std::string Translate(int slot, const char* key) const;
    std::string Format(int slot, const char* key, const std::vector<std::string>& args) const;

    /// Converts CS2 bracket color tokens ([default], [gold], [lightblue], ...) to \x01..\x10 bytes.
    static std::string FormatChatColors(std::string_view formattedChat);

    void SendChat(int slot, const std::string& formattedChat) const;
    void BroadcastChat(const std::string& formattedChat) const;

    void ShowToast(
        int slot,
        Tone tone,
        const std::string& title,
        const std::string& text,
        float sec = 6.0f,
        bool fallbackChat = true) const;

    void ShowPill(
        int slot,
        Tone tone,
        const std::string& badge,
        const std::string& title,
        const std::string& body,
        float sec = 6.0f,
        int64_t nowMs = 0,
        const std::string& ownerKey = "pill");

    void ShowAnnounce(
        int slot,
        Tone tone,
        const std::string& title,
        const std::string& subtitle,
        float sec = 6.0f,
        bool useReveal = false) const;

    void ShowTimer(
        int slot,
        const std::string& tag,
        const std::string& timeStr,
        const std::string& sub,
        Tone tone = Tone::Warn) const;
    void HideTimer(int slot) const;

    void ShowCountdown(int slot, const std::string& text, float sec, Tone tone = Tone::Warn) const;
    void HideCountdown(int slot) const;

    void ShowPromptHint(int slot, const std::string& key, const std::string& text, float progress = -1.0f) const;
    void HidePromptHint(int slot) const;

    void ShowBrandCorner(
        int slot,
        const std::string& tag,
        const std::string& title,
        const std::string& subtitle,
        Tone tone = Tone::Accent);

    void ShowMetric(
        int slot,
        const std::string& title,
        const std::vector<SlotHudRow>& rows,
        Tone tone = Tone::Info,
        float bar = -1.0f,
        const std::string& footLeftLabel = "",
        const std::string& footLeftValue = "",
        const std::string& footRightLabel = "",
        const std::string& footRightValue = "");

    void ShowKeyHints(
        int slot,
        const std::string& title,
        const std::vector<KeyHintItem>& items,
        Tone tone = Tone::Info,
        const std::string& tag = "",
        const std::string& footer = "");

    void ShowSummary(
        int slot,
        const std::string& title,
        const std::vector<SlotHudRow>& rows,
        Tone tone = Tone::Info,
        float sec = 8.0f,
        int64_t nowMs = 0,
        float bar = -1.0f,
        const std::string& footLeftLabel = "",
        const std::string& footLeftValue = "",
        const std::string& footRightLabel = "",
        const std::string& footRightValue = "",
        const std::string& ownerKey = "summary");

    void ShowPollTracker(
        int slot,
        const std::string& title,
        const std::string& tag,
        const std::vector<SlotHudRow>& rows,
        const std::string& footer,
        Tone tone = Tone::Accent,
        float durationSec = 0.0f,
        int64_t nowMs = 0,
        const std::string& ownerKey = "poll_tracker");
    void HidePollTracker(int slot, const std::string& ownerKey = "poll_tracker");

    void AddTickerFeed(int slot, Tone tone, const std::string& timeTag, const std::string& text, float sec) const;
    void ShowBottomTicker(int slot, const std::string& text, float sec, Tone tone = Tone::Info) const;
    void HideBottomTicker(int slot) const;

    void HideSlot(int slot, HudSlotKind kind);
    void HideAllHud(int slot);

    MenuBuilder BeginMenu(int slot, const std::string& title, const MenuOptions& opts) const;
    MenuBuilder BeginMenu(int slot, const std::string& title, bool freezeWhileOpen = false) const;

    void OpenMenuOrFallback(CCSPlayerController* player, MenuBuilder&& builder);
    void OpenMenuOrFallback(int slot, MenuBuilder&& builder);
    bool OpenAutoMenuOrDefer(CCSPlayerController* player, MenuBuilder&& builder, bool isAutoTriggered);
    bool OpenAutoMenuOrDefer(int slot, MenuBuilder&& builder, bool isAutoTriggered);

    void ClosePlayerMenu(CCSPlayerController* player);
    void ClosePlayerMenu(int slot);

private:
    struct ActiveSlotMenu
    {
        uint64_t generation = 0;
        std::vector<std::unique_ptr<IBaseMenu>> owned;
    };

    void AcquireCustomhud();
    void LoadTranslations();
    uint64_t ResolveSteamId(int slot) const;
    int ResolveLanguageOverrideIndex(int slot) const;
    bool AllowChatFallback() const noexcept;
    std::string TranslateOrDefault(int slot, const char* key, const char* fallback) const;
    std::string BuildPrefixedChat(std::string_view message) const;
    std::unique_ptr<IBaseMenu> CreateMenuInstance(int slot, const std::string& title, const MenuOptions& opts) const;
    void RenderPayload(int slot, const SlotHudPayload& payload) const;
    void HideRawSlot(int slot, HudSlotKind kind) const;
    void RetireMenuIfGeneration(int slot, uint64_t gen);

    const AdvertConfig* m_config = nullptr;
    PersistentStore* m_store = nullptr;
    PluginId m_customhudPluginId = -1;
#if defined(S2M_ADVERTSYSTEM_HAS_CUSTOMHUD) && S2M_ADVERTSYSTEM_HAS_CUSTOMHUD
    ICustomhudManager* m_customhud = nullptr;
#else
    void* m_customhud = nullptr;
#endif

    SlotArbitrator m_arbitrator;

    uint64_t m_nextMenuGen = 1;
    std::unordered_map<int, ActiveSlotMenu> m_activeMenus;
    std::vector<std::vector<std::unique_ptr<IBaseMenu>>> m_retiredMenus;
    std::vector<std::vector<std::unique_ptr<IBaseMenu>>> m_retiredPrev;
};

} // namespace s2m_advertsystem
