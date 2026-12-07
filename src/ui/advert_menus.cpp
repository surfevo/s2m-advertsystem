#include "ui/advert_menus.h"

#include "core/text_formatter.h"
#include "ui/hud_bridge.h"

#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModClients.h>
#include <source2mod/sdk/schema/classes/CCSPlayerController.h>

#include <algorithm>
#include <cstdio>

SOURCE2MOD_GLOBALVARS();

namespace s2m_advertsystem
{

void AdvertMenus::Initialize(AdvertRuntime* runtime, HudBridge* hud)
{
    m_runtime = runtime;
    m_hud = hud;
}

InteractiveUiCallbacks AdvertMenus::MakeUiCallbacks()
{
    InteractiveUiCallbacks cbs;
    cbs.open_prompt = [this](int slot, const PromptUiRequest& req) { return OpenPromptMenu(slot, req); };
    cbs.open_poll = [this](int slot, const PollUiRequest& req) { return OpenPollMenu(slot, req); };
    cbs.open_motd = [this](int slot, bool isAuto) { return OpenWelcomeMotd(slot, isAuto); };
    cbs.open_quickgrid = [this](int slot, const std::string& title, const std::vector<QuickGridTile>& tiles) {
        return OpenQuickGridMenu(slot, title, tiles);
    };
    return cbs;
}

void AdvertMenus::OpenAdminMenu(int slot)
{
    if (!m_runtime || !m_hud) return;

    MenuOptions opts;
    opts.position = MenuPosition::Left;
    auto builder = m_hud->BeginMenu(slot, m_hud->Translate(slot, "advert.menu.admin_title"), opts);
    IBaseMenu* root = builder.root;
    if (!root) return;

    root->AddMenuOption(m_hud->Translate(slot, "advert.menu.presets"), [this, slot](CCSPlayerController*, ChatMenuOption&) {
        OpenQuickPresetsMenu(slot);
    });
    root->AddMenuOption(m_hud->Translate(slot, "advert.menu.next_ad"), [this, slot](CCSPlayerController*, ChatMenuOption&) {
        const bool ok = m_runtime->BroadcastNextScheduled(true);
        m_hud->SendChat(slot, TextFormatter::FormatChat(
            ok ? m_hud->Translate(slot, "advert.msg.next_sent") : m_hud->Translate(slot, "advert.msg.no_eligible"),
            m_runtime->Config().general.enable_prefix, m_runtime->Config().general.prefix));
    });
    root->AddMenuOption(m_hud->Translate(slot, "advert.menu.dry_run"), [this, slot](CCSPlayerController*, ChatMenuOption&) {
        OpenDryRunMenu(slot);
    });
    root->AddMenuOption(m_hud->Translate(slot, "advert.menu.replay"), [this, slot](CCSPlayerController*, ChatMenuOption&) {
        OpenReplayMenu(slot);
    });
    const std::string quietLabel = std::string(m_hud->Translate(slot, "advert.menu.quiet_mode")) +
                                   (m_runtime->IsQuietMode() ? " [ON]" : " [OFF]");
    root->AddMenuOption(quietLabel, [this, slot](CCSPlayerController*, ChatMenuOption&) {
        m_runtime->SetQuietMode(!m_runtime->IsQuietMode());
        m_hud->SendChat(slot, TextFormatter::FormatChat(
            m_runtime->IsQuietMode() ? m_hud->Translate(slot, "advert.msg.quiet_on") : m_hud->Translate(slot, "advert.msg.quiet_off"),
            m_runtime->Config().general.enable_prefix, m_runtime->Config().general.prefix));
        OpenAdminMenu(slot);
    });
    root->AddMenuOption(m_hud->Translate(slot, "advert.menu.diagnostics"), [this, slot](CCSPlayerController*, ChatMenuOption&) {
        if (g_pSource2ModClients)
            g_pSource2ModClients->PrintToConsole(CPlayerSlot(slot), m_runtime->BuildDiagnosticsReport().c_str());
        m_hud->SendChat(slot, TextFormatter::FormatChat(
            m_hud->Translate(slot, "advert.msg.diag_printed"),
            m_runtime->Config().general.enable_prefix, m_runtime->Config().general.prefix));
    });
    root->AddMenuOption(m_hud->Translate(slot, "advert.menu.reload"), [this, slot](CCSPlayerController*, ChatMenuOption&) {
        std::string err;
        const bool ok = m_runtime->ReloadConfig(&err);
        m_hud->SendChat(slot, TextFormatter::FormatChat(
            ok ? m_hud->Translate(slot, "advert.msg.reloaded") : ("[lightred]Reload failed: [default]" + err),
            m_runtime->Config().general.enable_prefix, m_runtime->Config().general.prefix));
    });

    m_hud->OpenMenuOrFallback(slot, std::move(builder));
}

void AdvertMenus::OpenQuickPresetsMenu(int slot)
{
    if (!m_runtime || !m_hud) return;
    auto builder = m_hud->BeginMenu(slot, m_hud->Translate(slot, "advert.menu.presets"), false);
    IBaseMenu* root = builder.root;
    if (!root) return;

    const auto& presets = m_runtime->Config().quick_presets;
    if (presets.empty())
    {
        root->AddText(m_hud->Translate(slot, "advert.menu.empty"));
    }
    else
    {
        for (const auto& p : presets)
        {
            const std::string id = p.id;
            const std::string label = p.label.empty() ? p.id : p.label;
            root->AddMenuOption(label, [this, slot, id](CCSPlayerController*, ChatMenuOption&) {
                m_runtime->TriggerPreset(id);
                OpenAdminMenu(slot);
            });
        }
    }
    m_hud->OpenMenuOrFallback(slot, std::move(builder));
}

void AdvertMenus::OpenDryRunMenu(int slot)
{
    if (!m_runtime || !m_hud) return;
    auto builder = m_hud->BeginMenu(slot, m_hud->Translate(slot, "advert.menu.dry_run"), false);
    IBaseMenu* root = builder.root;
    if (!root) return;

    const auto& entries = m_runtime->Config().broadcasts.entries;
    if (entries.empty())
    {
        root->AddText(m_hud->Translate(slot, "advert.menu.empty"));
    }
    else
    {
        for (const auto& e : entries)
        {
            const std::string id = e.id;
            root->AddMenuOption(id + " (" + std::string(ToString(e.channel)) + ")", [this, slot, id](CCSPlayerController*, ChatMenuOption&) {
                DryRunReport rep;
                if (m_runtime->SimulateEntry(id, rep))
                {
                    m_hud->SendChat(slot, TextFormatter::FormatChat(
                        "[gold]Dry-Run [" + id + "]:[default] " + rep.FormatSummary(),
                        m_runtime->Config().general.enable_prefix, m_runtime->Config().general.prefix));
                }
            });
        }
    }
    m_hud->OpenMenuOrFallback(slot, std::move(builder));
}

void AdvertMenus::OpenReplayMenu(int slot)
{
    if (!m_runtime || !m_hud) return;
    auto builder = m_hud->BeginMenu(slot, m_hud->Translate(slot, "advert.menu.replay"), false);
    IBaseMenu* root = builder.root;
    if (!root) return;

    const auto items = m_runtime->ReplayHistory();
    if (items.empty())
    {
        root->AddText(m_hud->Translate(slot, "advert.menu.empty"));
    }
    else
    {
        for (size_t i = 0; i < items.size(); ++i)
        {
            const std::string label = TextFormatter::FormatPanorama(items[i].title.empty() ? items[i].text : items[i].title, 48);
            root->AddMenuOption(label, [this, slot, i](CCSPlayerController*, ChatMenuOption&) {
                m_runtime->ReplayHistoryItem(i);
                m_hud->SendChat(slot, TextFormatter::FormatChat(
                    m_hud->Translate(slot, "advert.msg.replayed"),
                    m_runtime->Config().general.enable_prefix, m_runtime->Config().general.prefix));
            });
        }
    }
    m_hud->OpenMenuOrFallback(slot, std::move(builder));
}

void AdvertMenus::OpenPreferencesMenu(int slot)
{
    if (!m_runtime || !m_hud) return;
    const auto* st = m_runtime->Slots().GetActive(slot);
    const uint64_t sid = st ? st->steam_id64 : 0;

    auto builder = m_hud->BeginMenu(slot, m_hud->Translate(slot, "advert.menu.prefs_title"), false);
    IBaseMenu* root = builder.root;
    if (!root) return;

    const bool hudOn = sid == 0 || m_runtime->Store().IsHudEnabled(sid);
    root->AddMenuOption(
        m_hud->Translate(slot, "advert.menu.pref_hud") + (hudOn ? " [ON]" : " [OFF]"),
        [this, slot, hudOn](CCSPlayerController*, ChatMenuOption&) {
            m_runtime->SetPlayerHudEnabled(slot, !hudOn);
            OpenPreferencesMenu(slot);
        });

    const bool sndMuted = sid != 0 && m_runtime->Store().IsSoundsMuted(sid);
    root->AddMenuOption(
        m_hud->Translate(slot, "advert.menu.pref_sounds") + (!sndMuted ? " [ON]" : " [OFF]"),
        [this, slot, sndMuted](CCSPlayerController*, ChatMenuOption&) {
            m_runtime->SetPlayerSoundsMuted(slot, !sndMuted);
            OpenPreferencesMenu(slot);
        });

    const std::string curLang = st && !st->language.empty() ? st->language : m_runtime->Config().general.default_language;
    const std::string nextLang = (curLang == "tr") ? "en" : "tr";
    root->AddMenuOption(
        m_hud->Translate(slot, "advert.menu.pref_lang") + " [" + curLang + "]",
        [this, slot, nextLang](CCSPlayerController*, ChatMenuOption&) {
            m_runtime->SetPlayerLanguage(slot, nextLang);
            OpenPreferencesMenu(slot);
        });

    static constexpr Category kCats[] = {
        Category::Ad, Category::Info, Category::Tip, Category::Event, Category::Announcement, Category::Social
    };
    for (Category cat : kCats)
    {
        const bool muted = sid != 0 && m_runtime->Store().IsCategoryMuted(sid, cat);
        root->AddMenuOption(
            std::string(ToString(cat)) + (muted ? " [MUTED]" : " [ON]"),
            [this, slot, cat](CCSPlayerController*, ChatMenuOption&) {
                m_runtime->TogglePlayerCategoryMute(slot, cat);
                OpenPreferencesMenu(slot);
            });
    }

    m_hud->OpenMenuOrFallback(slot, std::move(builder));
}

void AdvertMenus::OpenInboxMenu(int slot)
{
    if (!m_runtime || !m_hud) return;
    auto builder = m_hud->BeginMenu(slot, m_hud->Translate(slot, "advert.menu.inbox_title"), false);
    IBaseMenu* root = builder.root;
    if (!root) return;

    const auto records = m_runtime->GetPlayerInbox(slot);
    if (records.empty())
    {
        root->AddText(m_hud->Translate(slot, "advert.menu.empty"));
    }
    else
    {
        for (const auto& rec : records)
        {
            const std::string title = TextFormatter::FormatPanorama(rec.title.empty() ? rec.text : rec.title, 44);
            const std::string fullText = rec.text;
            const std::string cmd = rec.action_command;
            root->AddMenuOption(title, [this, slot, title, fullText, cmd](CCSPlayerController*, ChatMenuOption&) {
                m_hud->SendChat(slot, TextFormatter::FormatChat(
                    "[gold]" + title + ":[default] " + fullText,
                    m_runtime->Config().general.enable_prefix, m_runtime->Config().general.prefix));
                if (!cmd.empty() && g_pSource2ModClients)
                    g_pSource2ModClients->ExecuteClientCommandFromServer(CPlayerSlot(slot), cmd.c_str());
            });
        }
    }

    m_hud->OpenMenuOrFallback(slot, std::move(builder));
}

bool AdvertMenus::OpenWelcomeMotd(int slot, bool isAuto)
{
    if (!m_runtime || !m_hud) return false;
    const auto& w = m_runtime->Config().welcome;
    const std::string title = m_runtime->ExpandForSlot(w.motd_title.empty() ? w.title : w.motd_title, slot);

    MenuOptions opts;
    opts.position = MenuPosition::Center;
    opts.dim_background = true;
    auto builder = m_hud->BeginMenu(slot, title, opts);
    IBaseMenu* root = builder.root;
    if (!root) return false;

    for (const auto& sec : w.motd_sections)
    {
        const std::string sTitle = m_runtime->ExpandForSlot(sec.title, slot);
        const std::string sBody = m_runtime->ExpandForSlot(sec.body, slot);
        root->AddText(TextFormatter::FormatPanorama(sTitle + ": " + sBody, 96));
    }
    root->AddMenuOption(m_hud->Translate(slot, "advert.menu.prefs_title"), [this, slot](CCSPlayerController*, ChatMenuOption&) {
        OpenPreferencesMenu(slot);
    });
    root->AddMenuOption(m_hud->Translate(slot, "advert.menu.changelog_title"), [this, slot](CCSPlayerController*, ChatMenuOption&) {
        OpenChangelogMotd(slot);
    });

    if (isAuto)
        return m_hud->OpenAutoMenuOrDefer(slot, std::move(builder), true);
    m_hud->OpenMenuOrFallback(slot, std::move(builder));
    return true;
}

void AdvertMenus::OpenChangelogMotd(int slot)
{
    if (!m_runtime || !m_hud) return;
    m_runtime->MarkChangelogSeen(slot);

    const auto& cl = m_runtime->Config().changelog;
    const std::string title = m_hud->Translate(slot, "advert.menu.changelog_title") + " v" + cl.current_version;
    MenuOptions opts;
    opts.position = MenuPosition::Center;
    auto builder = m_hud->BeginMenu(slot, title, opts);
    IBaseMenu* root = builder.root;
    if (!root) return;

    if (cl.entries.empty())
    {
        root->AddText(m_hud->Translate(slot, "advert.menu.empty"));
    }
    else
    {
        for (const auto& e : cl.entries)
        {
            root->AddText("v" + e.version + " - " + e.title);
            for (const auto& line : e.items)
                root->AddText(" * " + line);
        }
    }

    m_hud->OpenMenuOrFallback(slot, std::move(builder));
}

bool AdvertMenus::OpenQuickGridMenu(
    int slot, const std::string& titleOverride, const std::vector<QuickGridTile>& tilesOverride)
{
    if (!m_runtime || !m_hud) return false;
    const auto& tiles = tilesOverride.empty() ? m_runtime->Config().hud.quick_grid_tiles : tilesOverride;
    const std::string title = titleOverride.empty() ? m_runtime->Config().hud.quick_grid_title : titleOverride;

    MenuOptions opts;
    opts.position = MenuPosition::Center;
    opts.grid = true;
    auto builder = m_hud->BeginMenu(slot, title, opts);
    IBaseMenu* root = builder.root;
    if (!root) return false;

    for (const auto& t : tiles)
    {
        const std::string label = t.subtitle.empty() ? t.title : (t.title + "\n" + t.subtitle);
        const std::string cmd = t.command;
        root->AddMenuOption(label, [slot, cmd](CCSPlayerController*, ChatMenuOption&) {
            if (!cmd.empty() && g_pSource2ModClients)
            {
                std::string clean = cmd;
                while (!clean.empty() && (clean.front() == '!' || clean.front() == '/' || clean.front() == ' '))
                    clean.erase(clean.begin());
                if (!clean.empty())
                    g_pSource2ModClients->ExecuteClientCommandFromServer(CPlayerSlot(slot), clean.c_str());
            }
        });
    }

    m_hud->OpenMenuOrFallback(slot, std::move(builder));
    return true;
}

bool AdvertMenus::OpenPromptMenu(int slot, const PromptUiRequest& req)
{
    if (!m_runtime || !m_hud) return false;
    MenuOptions opts;
    opts.position = MenuPosition::Right;
    opts.freeze_while_open = false;
    opts.capture_when_dead = true;
    auto builder = m_hud->BeginMenu(slot, TextFormatter::FormatPanorama(req.title, 48), opts);
    IBaseMenu* root = builder.root;
    if (!root) return false;

    if (!req.text.empty())
        root->AddText(TextFormatter::FormatPanorama(req.text, 96));

    root->AddMenuOption(req.action_label.empty() ? "Ac" : req.action_label,
        [this, slot, req](CCSPlayerController*, ChatMenuOption&) {
            m_runtime->HandlePromptResponse(slot, req.entry_id, true, req.action_command, req.dismiss_behavior, req.snooze_hours, false);
            m_hud->ClosePlayerMenu(slot);
        });

    if (req.dismiss_behavior == DismissBehavior::Snooze)
    {
        root->AddMenuOption(m_hud->Translate(slot, "advert.menu.snooze"),
            [this, slot, req](CCSPlayerController*, ChatMenuOption&) {
                m_runtime->HandlePromptResponse(slot, req.entry_id, false, {}, DismissBehavior::Snooze, req.snooze_hours, true);
                m_hud->ClosePlayerMenu(slot);
            });
    }
    else if (req.dismiss_behavior == DismissBehavior::DismissForever)
    {
        root->AddMenuOption(m_hud->Translate(slot, "advert.menu.dismiss_forever"),
            [this, slot, req](CCSPlayerController*, ChatMenuOption&) {
                m_runtime->HandlePromptResponse(slot, req.entry_id, false, {}, DismissBehavior::DismissForever, 0, false);
                m_hud->ClosePlayerMenu(slot);
            });
    }

    if (req.is_auto)
        return m_hud->OpenAutoMenuOrDefer(slot, std::move(builder), true);
    m_hud->OpenMenuOrFallback(slot, std::move(builder));
    return true;
}

bool AdvertMenus::OpenPollMenu(int slot, const PollUiRequest& req)
{
    if (!m_runtime || !m_hud) return false;
    MenuOptions opts;
    opts.position = MenuPosition::Right;
    opts.freeze_while_open = req.use_mouse;
    opts.capture_when_dead = true;
    auto builder = m_hud->BeginMenu(slot, TextFormatter::FormatPanorama(req.eyebrow + ": " + req.question, 60), opts);
    IBaseMenu* root = builder.root;
    if (!root) return false;

    for (size_t i = 0; i < req.options.size(); ++i)
    {
        const int oneBased = static_cast<int>(i + 1);
        root->AddMenuOption(req.options[i], [this, slot, oneBased](CCSPlayerController*, ChatMenuOption&) {
            const PollVoteOutcome res = m_runtime->CastVote(slot, oneBased);
            if (res.accepted)
            {
                m_hud->SendChat(slot, TextFormatter::FormatChat(
                    m_hud->Translate(slot, res.changed_vote ? "advert.msg.vote_changed" : "advert.msg.vote_recorded"),
                    m_runtime->Config().general.enable_prefix, m_runtime->Config().general.prefix));
            }
            m_hud->ClosePlayerMenu(slot);
        });
    }

    if (req.is_auto)
        return m_hud->OpenAutoMenuOrDefer(slot, std::move(builder), true);
    m_hud->OpenMenuOrFallback(slot, std::move(builder));
    return true;
}

} // namespace s2m_advertsystem
