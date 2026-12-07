#pragma once

#include "api/public_api.h"
#include "runtime/advert_runtime.h"
#include "runtime/external_service.h"
#include "runtime/sound_service.h"
#include "ui/advert_menus.h"
#include "ui/command_handler.h"
#include "ui/hud_bridge.h"

#include <source2mod/ISource2ModHooks.h>
#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/ISource2ModTypes.h>

class S2MAdvertSystemPlugin final : public ISource2ModPlugin, public ISource2ModListener
{
public:
    bool Load(ISource2ModAPI* api, char* error, size_t maxlen, bool late) override;
    bool Unload(char* error, size_t maxlen) override;

    const char* GetAuthor() override { return "Devrim"; }
    const char* GetName() override { return "s2m-advertsystem"; }
    const char* GetDescription() override { return "Native C++20 CS2 Announcement, Interactive Poll/CTA, Countdown & Panorama HUD Engine for Source2Mod"; }
    const char* GetVersion() override { return "1.0.0"; }

    void OnAllSource2ModPluginsLoaded() override;
    void OnPluginLoad(PluginId id, const char* pszName) override;
    void OnPluginUnload(PluginId id, const char* pszName) override;
    void OnLevelInit(
        const char* pszMapName,
        const char* pszMapEntities,
        const char* pszOldLevel,
        const char* pszLandmarkName,
        bool bLoadGame,
        bool bBackground) override;
    void OnLevelShutdown() override;
    void OnClientAuthorized(CPlayerSlot slot, uint64 iSteamID64) override;
    void* OnSource2ModQuery(const char* pszIface, int* pRet) override;

private:
    HookReturn<void> OnClientPutInServer(ClientPutInServerContext& ctx, bool post);
    HookReturn<void> OnClientDisconnect(ClientDisconnectContext& ctx, bool post);

    s2m_advertsystem::HudBridge m_hud;
    s2m_advertsystem::SoundService m_sound;
    s2m_advertsystem::ExternalService m_external;
    s2m_advertsystem::AdvertRuntime m_runtime;
    s2m_advertsystem::AdvertMenus m_menus;
    s2m_advertsystem::CommandHandler m_commands;
    s2m_advertsystem::AdvertPublicApi m_publicApi;

    Source2ModHookId m_hPutInServer = 0;
    Source2ModHookId m_hDisconnect = 0;
};
