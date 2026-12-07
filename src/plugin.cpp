#include "plugin.h"

#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModHooks.h>
#include <source2mod/ISource2ModMaps.h>

#include <cstring>

S2MAdvertSystemPlugin g_Plugin;
SOURCE2MOD_EXPOSE(g_Plugin);

bool S2MAdvertSystemPlugin::Load(ISource2ModAPI* api, char* error, size_t maxlen, bool late)
{
    SOURCE2MOD_SAVEVARS();
    (void)error;
    (void)maxlen;

    api->AddListener(this);

    m_runtime.Initialize(&m_hud, &m_sound, &m_external);
    m_hud.Load();
    m_sound.Load();

    m_menus.Initialize(&m_runtime, &m_hud);
    m_runtime.SetInteractiveUiCallbacks(m_menus.MakeUiCallbacks());

    m_publicApi.Initialize(&m_runtime);
    m_publicApi.Load();
    m_runtime.SetListenerCallbacks(m_publicApi.MakeCallbacks());

    m_commands.Initialize(&m_runtime, &m_menus, &m_hud, &m_external);
    m_commands.Load();

    m_runtime.Load(late);

    if (g_pSource2ModHooks)
    {
        if (m_hPutInServer == 0)
        {
            m_hPutInServer = g_pSource2ModHooks->Hook(
                HookPoint::ClientPutInServer,
                HookTarget::All(),
                [this](ClientPutInServerContext& ctx, bool post) { return OnClientPutInServer(ctx, post); },
                true);
        }
        if (m_hDisconnect == 0)
        {
            m_hDisconnect = g_pSource2ModHooks->Hook(
                HookPoint::ClientDisconnect,
                HookTarget::All(),
                [this](ClientDisconnectContext& ctx, bool post) { return OnClientDisconnect(ctx, post); },
                false);
        }
    }

    if (late && g_pSource2ModMaps)
    {
        if (const char* mapName = g_pSource2ModMaps->GetCurrentMap(); mapName && mapName[0] != '\0')
            m_runtime.OnMapStart(mapName);
    }

    SOURCE2MOD_LOG("s2m-advertsystem v%s loaded%s.\n", GetVersion(), late ? " [hot reload]" : "");
    return true;
}

bool S2MAdvertSystemPlugin::Unload(char* error, size_t maxlen)
{
    (void)error;
    (void)maxlen;

    if (g_pSource2ModHooks)
    {
        if (m_hPutInServer != 0) { g_pSource2ModHooks->Unhook(m_hPutInServer); m_hPutInServer = 0; }
        if (m_hDisconnect != 0) { g_pSource2ModHooks->Unhook(m_hDisconnect); m_hDisconnect = 0; }
    }

    m_commands.Unload();
    m_runtime.Unload();
    m_publicApi.Unload();
    m_sound.Unload();
    m_hud.Unload();
    return true;
}

void S2MAdvertSystemPlugin::OnAllSource2ModPluginsLoaded()
{
    m_hud.OnAllPluginsLoaded();
}

void S2MAdvertSystemPlugin::OnPluginLoad(PluginId id, const char* pszName)
{
    m_hud.OnPluginLoad(id, pszName);
}

void S2MAdvertSystemPlugin::OnPluginUnload(PluginId id, const char* /*pszName*/)
{
    m_hud.OnPluginUnload(id);
}

void S2MAdvertSystemPlugin::OnLevelInit(
    const char* pszMapName,
    const char*,
    const char*,
    const char*,
    bool,
    bool)
{
    m_runtime.OnMapStart(pszMapName ? pszMapName : "");
}

void S2MAdvertSystemPlugin::OnLevelShutdown()
{
    m_runtime.OnMapEnd();
}

void S2MAdvertSystemPlugin::OnClientAuthorized(CPlayerSlot slot, uint64 iSteamID64)
{
    m_runtime.OnClientAuthorized(slot.Get(), static_cast<uint64_t>(iSteamID64));
}

void* S2MAdvertSystemPlugin::OnSource2ModQuery(const char* pszIface, int* pRet)
{
    if (pszIface && std::strcmp(pszIface, S2M_ADVERTSYSTEM_API_INTERFACE) == 0)
    {
        if (pRet) *pRet = SOURCE2MOD_IFACE_OK;
        return static_cast<s2m_advertsystem::IAdvertSystemAPI*>(&m_publicApi);
    }
    if (pRet) *pRet = SOURCE2MOD_IFACE_FAILED;
    return nullptr;
}

HookReturn<void> S2MAdvertSystemPlugin::OnClientPutInServer(ClientPutInServerContext& ctx, bool /*post*/)
{
    m_runtime.OnClientPutInServer(ctx.slot.Get(), false);
    return HookReturn<void>::Ignore();
}

HookReturn<void> S2MAdvertSystemPlugin::OnClientDisconnect(ClientDisconnectContext& ctx, bool /*post*/)
{
    m_runtime.OnClientDisconnect(ctx.slot.Get());
    return HookReturn<void>::Ignore();
}
