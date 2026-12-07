#pragma once

#include "core/config_models.h"
#include "runtime/advert_runtime.h"

#include <string>
#include <vector>

namespace s2m_advertsystem
{

class HudBridge;

/// Interactive Panorama HudMenu + CenterHtmlMenu fallback screens for admins and players.
class AdvertMenus
{
public:
    void Initialize(AdvertRuntime* runtime, HudBridge* hud);

    /// Wires OpenPromptMenu, OpenPollMenu, OpenWelcomeMotd, and OpenQuickGridMenu into AdvertRuntime.
    InteractiveUiCallbacks MakeUiCallbacks();

    void OpenAdminMenu(int slot);
    void OpenQuickPresetsMenu(int slot);
    void OpenDryRunMenu(int slot);
    void OpenReplayMenu(int slot);

    void OpenPreferencesMenu(int slot);
    void OpenInboxMenu(int slot);
    bool OpenWelcomeMotd(int slot, bool isAuto = false);
    void OpenChangelogMotd(int slot);
    bool OpenQuickGridMenu(int slot, const std::string& titleOverride = {}, const std::vector<QuickGridTile>& tilesOverride = {});

    bool OpenPromptMenu(int slot, const PromptUiRequest& req);
    bool OpenPollMenu(int slot, const PollUiRequest& req);

private:
    AdvertRuntime* m_runtime = nullptr;
    HudBridge* m_hud = nullptr;
};

} // namespace s2m_advertsystem
