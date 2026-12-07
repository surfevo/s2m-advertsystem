#pragma once

#include <source2mod/ISource2ModCommands.h>

#include <string>
#include <vector>

namespace s2m_advertsystem
{

class AdvertRuntime;
class AdvertMenus;
class HudBridge;
class ExternalService;

/// Registers and dispatches all configurable player, admin, and console/RCON commands.
class CommandHandler
{
public:
    void Initialize(AdvertRuntime* runtime, AdvertMenus* menus, HudBridge* hud, ExternalService* external);
    void Load();
    void Unload();
    void ReloadCommands();

private:
    void RegisterCmd(const std::string& name, ChatHandler handler, const char* permission = nullptr);
    void Reply(const Source2ModCommandContext& ctx, const std::string& msg) const;
    static std::vector<std::string> ParseQuotedArgs(const std::string& raw);

    AdvertRuntime* m_runtime = nullptr;
    AdvertMenus* m_menus = nullptr;
    HudBridge* m_hud = nullptr;
    ExternalService* m_external = nullptr;
    std::vector<Source2ModCommandId> m_registeredIds;
};

} // namespace s2m_advertsystem
