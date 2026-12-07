#include "ui/command_handler.h"

#include "core/advert_types.h"
#include "core/text_formatter.h"
#include "runtime/advert_runtime.h"
#include "runtime/external_service.h"
#include "ui/advert_menus.h"
#include "ui/hud_bridge.h"

#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModCommands.h>

#include <cstdlib>
#include <string>
#include <vector>

SOURCE2MOD_GLOBALVARS();

namespace s2m_advertsystem
{

void CommandHandler::Initialize(AdvertRuntime* runtime, AdvertMenus* menus, HudBridge* hud, ExternalService* external)
{
    m_runtime = runtime;
    m_menus = menus;
    m_hud = hud;
    m_external = external;
}

void CommandHandler::Load()
{
    Unload();
    if (!m_runtime || !g_pSource2ModCommands) return;

    const auto& cmds = m_runtime->Config().commands;
    const char* adminPerm = cmds.admin_permission.empty() ? nullptr : cmds.admin_permission.c_str();

    // Admin menu / instant broadcast
    auto handleAdverts = [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, bool) {
        const int slot = ctx.GetPlayerSlot().Get();
        const std::string body = args.ArgS() ? args.ArgS() : "";
        if (!body.empty())
        {
            m_runtime->TriggerToast("Duyuru", body, Tone::Info, 0.0f, TargetTeam::All, -1, {}, true);
            if (m_external) m_external->SendDiscordBroadcast("Duyuru", body, Tone::Info, "ADMIN", m_runtime->CurrentMap());
            return;
        }
        if (slot >= 0 && m_menus)
            m_menus->OpenAdminMenu(slot);
        else
            Reply(ctx, m_runtime->BuildDiagnosticsReport());
    };
    RegisterCmd(cmds.adverts, handleAdverts, adminPerm);
    if (cmds.duyuru != cmds.adverts)
        RegisterCmd(cmds.duyuru, handleAdverts, adminPerm);

    RegisterCmd(cmds.pillduyuru, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, bool) {
        const std::string body = args.ArgS() ? args.ArgS() : "";
        if (body.empty()) { Reply(ctx, "Usage: !pillduyuru <message>"); return; }
        m_runtime->TriggerPill("DUYURU", "Duyuru", body, Tone::Accent);
    }, adminPerm);

    RegisterCmd(cmds.sesliduyuru, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, bool) {
        if (args.ArgC() < 2) { Reply(ctx, "Usage: !sesliduyuru <clip_id>"); return; }
        const bool ok = m_runtime->PlayAudioClip(args.Arg(1));
        Reply(ctx, ok ? "Audio clip played." : "Audio clip not found.");
    }, adminPerm);

    RegisterCmd(cmds.gerisayim, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, bool) {
        if (args.ArgC() < 2) { Reply(ctx, "Usage: !gerisayim <sec|dur> [title]"); return; }
        const std::string first = args.Arg(1);
        if (first == "dur" || first == "stop")
        {
            m_runtime->StopCountdown(true);
            return;
        }
        const int sec = std::atoi(first.c_str());
        if (sec <= 0) { Reply(ctx, "Invalid countdown duration."); return; }
        std::string title = "Geri Sayim";
        if (args.ArgC() >= 3)
        {
            title.clear();
            for (int i = 2; i < args.ArgC(); ++i)
            {
                if (!title.empty()) title += ' ';
                title += args.Arg(i);
            }
        }
        m_runtime->StartCountdown(sec, title, {}, "Admin", Tone::Warn);
    }, adminPerm);

    RegisterCmd(cmds.anket, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, bool) {
        if (args.ArgC() >= 2)
        {
            const std::string a1 = args.Arg(1);
            if (a1 == "bitir" || a1 == "stop")
            {
                m_runtime->StopPoll(true);
                return;
            }
        }
        const auto tokens = ParseQuotedArgs(args.ArgS() ? args.ArgS() : "");
        if (tokens.size() < 3)
        {
            Reply(ctx, "Usage: !anket \"Question\" \"Opt 1\" \"Opt 2\" [\"Opt 3\"] [\"Opt 4\"]");
            return;
        }
        PollRequest req;
        req.eyebrow = "CANLI ANKET";
        req.question = tokens[0];
        req.duration_seconds = 30;
        req.started_by = "Admin";
        for (size_t i = 1; i < tokens.size() && i <= 4; ++i)
            req.options.push_back(PollOptionInput{tokens[i], {}});
        m_runtime->StartPoll(req, false);
    }, adminPerm);

    RegisterCmd(cmds.nabiz, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs&, bool) {
        if (!m_runtime->StartQuickFeedback(false))
            Reply(ctx, "Feedback pulse is disabled.");
    }, adminPerm);

    RegisterCmd(cmds.sessizmod, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs&, bool) {
        const bool next = !m_runtime->IsQuietMode();
        m_runtime->SetQuietMode(next);
        Reply(ctx, next ? "Quiet mode: ON" : "Quiet mode: OFF");
    }, adminPerm);

    RegisterCmd(cmds.sonrakiduyuru, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs&, bool) {
        const bool ok = m_runtime->BroadcastNextScheduled(true);
        Reply(ctx, ok ? "Broadcast sent." : "No eligible broadcast.");
    }, adminPerm);

    // Player commands
    RegisterCmd(cmds.oy, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, bool) {
        const int slot = ctx.GetPlayerSlot().Get();
        if (slot < 0) return;
        if (args.ArgC() < 2)
        {
            if (m_runtime->Poll().IsActive() && m_menus)
            {
                PollUiRequest req;
                req.eyebrow = m_runtime->Poll().Eyebrow();
                req.question = m_runtime->Poll().Question();
                req.options = m_runtime->Poll().OptionLabels();
                req.is_feedback = m_runtime->Poll().IsFeedback();
                req.is_auto = false;
                m_menus->OpenPollMenu(slot, req);
            }
            else
            {
                Reply(ctx, "No active poll.");
            }
            return;
        }
        const int opt = std::atoi(args.Arg(1));
        const PollVoteOutcome res = m_runtime->CastVote(slot, opt);
        if (res.accepted)
            Reply(ctx, res.changed_vote ? "Vote updated." : "Vote recorded.");
        else
            Reply(ctx, "Vote failed: " + res.error_key);
    });

    RegisterCmd(cmds.bildirimler, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs&, bool) {
        const int slot = ctx.GetPlayerSlot().Get();
        if (slot >= 0 && m_menus) m_menus->OpenPreferencesMenu(slot);
    });

    auto openInbox = [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs&, bool) {
        const int slot = ctx.GetPlayerSlot().Get();
        if (slot >= 0 && m_menus) m_menus->OpenInboxMenu(slot);
    };
    RegisterCmd(cmds.inbox, openInbox);
    if (!cmds.inbox_alias.empty() && cmds.inbox_alias != cmds.inbox)
        RegisterCmd(cmds.inbox_alias, openInbox);

    RegisterCmd(cmds.yenilikler, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs&, bool) {
        const int slot = ctx.GetPlayerSlot().Get();
        if (slot >= 0 && m_menus) m_menus->OpenChangelogMotd(slot);
    });

    RegisterCmd(cmds.hosgeldin, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs&, bool) {
        const int slot = ctx.GetPlayerSlot().Get();
        if (slot >= 0 && m_menus) m_menus->OpenWelcomeMotd(slot, false);
    });

    RegisterCmd(cmds.kisayollar, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs&, bool) {
        const int slot = ctx.GetPlayerSlot().Get();
        if (slot >= 0 && m_menus) m_menus->OpenQuickGridMenu(slot);
    });

    RegisterCmd(cmds.duyurukapat, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, bool) {
        const int slot = ctx.GetPlayerSlot().Get();
        if (slot < 0) return;
        Category cat = Category::Ad;
        if (args.ArgC() >= 2 && !TryParseCategory(args.Arg(1), cat))
        {
            Reply(ctx, "Unknown category (ad, info, tip, event, announcement, social).");
            return;
        }
        const auto* st = m_runtime->Slots().GetActive(slot);
        if (st && st->steam_id64 != 0 && !m_runtime->Store().IsCategoryMuted(st->steam_id64, cat))
            m_runtime->TogglePlayerCategoryMute(slot, cat);
        Reply(ctx, std::string("Muted category: ") + std::string(ToString(cat)));
    });

    RegisterCmd(cmds.duyuruac, [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, bool) {
        const int slot = ctx.GetPlayerSlot().Get();
        if (slot < 0) return;
        Category cat = Category::Ad;
        if (args.ArgC() >= 2 && !TryParseCategory(args.Arg(1), cat))
        {
            Reply(ctx, "Unknown category (ad, info, tip, event, announcement, social).");
            return;
        }
        const auto* st = m_runtime->Slots().GetActive(slot);
        if (st && st->steam_id64 != 0 && m_runtime->Store().IsCategoryMuted(st->steam_id64, cat))
            m_runtime->TogglePlayerCategoryMute(slot, cat);
        Reply(ctx, std::string("Unmuted category: ") + std::string(ToString(cat)));
    });

    // Server/Admin console commands
    auto handleReload = [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs&, bool) {
        std::string err;
        const bool ok = m_runtime->ReloadConfig(&err);
        Reply(ctx, ok ? "s2m-advertsystem config reloaded." : ("Reload failed: " + err));
    };
    RegisterCmd(cmds.advertsystem_reload, handleReload, adminPerm);
    if (cmds.advertsystem_reload != "s2m_advert_reload")
        RegisterCmd("s2m_advert_reload", handleReload, adminPerm);

    RegisterCmd("s2m_advert_diag", [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs&, bool) {
        Reply(ctx, m_runtime->BuildDiagnosticsReport());
    }, adminPerm);

    RegisterCmd("s2m_advert_push", [this](const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, bool) {
        const std::string raw = args.ArgS() ? args.ArgS() : "";
        if (!m_external || raw.empty())
        {
            Reply(ctx, "Usage: s2m_advert_push <json|base64:...>");
            return;
        }
        std::string msg;
        const bool ok = m_external->DispatchPushCommand(
            raw,
            [this](const PushPayload& payload, std::string& execMsg) {
                return m_runtime->ExecutePushPayload(payload, execMsg);
            },
            msg);
        Reply(ctx, (ok ? "[OK] " : "[ERR] ") + msg);
    }, adminPerm);
}

void CommandHandler::Unload()
{
    if (g_pSource2ModCommands)
    {
        for (const auto id : m_registeredIds)
            g_pSource2ModCommands->UnregisterConCommand(id);
    }
    m_registeredIds.clear();
}

void CommandHandler::ReloadCommands()
{
    Load();
}

void CommandHandler::RegisterCmd(const std::string& name, ChatHandler handler, const char* permission)
{
    if (name.empty() || !g_pSource2ModCommands) return;
    const Source2ModCommandId id = g_pSource2ModCommands->RegisterConCommand(name.c_str(), std::move(handler), permission);
    if (id != 0) m_registeredIds.push_back(id);
}

void CommandHandler::Reply(const Source2ModCommandContext& ctx, const std::string& msg) const
{
    if (!g_pSource2ModCommands) return;
    g_pSource2ModCommands->ReplyToCommand(ctx, msg.c_str());
}

std::vector<std::string> CommandHandler::ParseQuotedArgs(const std::string& raw)
{
    std::vector<std::string> out;
    size_t i = 0;
    const size_t n = raw.size();
    while (i < n)
    {
        while (i < n && (raw[i] == ' ' || raw[i] == '\t')) ++i;
        if (i >= n) break;
        std::string tok;
        if (raw[i] == '"')
        {
            ++i;
            while (i < n && raw[i] != '"')
            {
                if (raw[i] == '\\' && i + 1 < n) { ++i; }
                tok.push_back(raw[i++]);
            }
            if (i < n && raw[i] == '"') ++i;
        }
        else
        {
            while (i < n && raw[i] != ' ' && raw[i] != '\t')
                tok.push_back(raw[i++]);
        }
        if (!tok.empty()) out.push_back(std::move(tok));
    }
    return out;
}

} // namespace s2m_advertsystem
