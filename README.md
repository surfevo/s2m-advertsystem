# s2m-advertsystem

Native **C++20** CS2 announcement, interactive CTA/poll/countdown, and Panorama HUD communication engine built from scratch for **Source2Mod** (Stable Tier ABI).

## Features
- **Scheduled & Targeted Broadcasts:** Sequential & weighted-random rotation, Visibility Matrix (`Always`, `Warmup`, `FreezeTime`, `LiveRound`, `RoundEnd`, `DeadOrSpec`, `CombatSafe`, `AliveOnly`) + bounded Deferred Flush Queue, attention budgets, coalescing `(xN)`, wildcard map filters (`de_*`, `!de_dust2`), schedule windows (including midnight wrap-around), and Dry-Run simulation.
- **Single-Pass Placeholder Engine:** `{MAP}`, `{PLAYERS}`, `{MAXPLAYERS}`, `{TIME}`, `{SHORTTIME}`, `{DATE}`, `{SERVERNAME}`, `{DISCORD}`, `{WEBSITE}`, `{ROUND}`, `{TIMELEFT}`, `{NEXTMAP}`, `{NAME}`, `{STEAMID64}`, `{PLAYTIME}`, `{COUNTDOWN:<id>}`, plus external `IAdvertSystemAPI` placeholders.
- **Hybrid Panorama HUD + Fallback:** Native `CustomhudManager_s2m` (`ICustomhudManager005` + `HudMenu`) with single-slot priority arbitration (`SlotArbitrator`), open-menu preemption guard, per-player HUD opt-out (`!bildirimler`), and seamless `CenterHtmlMenu` + Chat fallback.
- **Interactive Communication:** Welcome/leave notices, unread changelog alerts (`!yenilikler`), clickable CTA prompts (`Snooze` / `DismissForever`), live polls (`!anket`, `!oy`), map pulse feedback (`!nabiz`), 5 Hz countdowns (`!gerisayim`), and QuickGrid hub (`!kisayollar`).
- **Audio, Discord & Automation:** `ISource2ModSounds` + `.vsndevts` precache, atomic JSON persistence (`players.json`, `analytics.json`, `state.json`), `ISource2ModHTTP` Discord Webhooks, and `s2m_advert_push <json|base64:...>`.
- **Modular Dual Public API:** C++ `IAdvertSystemAPI` (`S2MAdvertSystemAPI001`) + SourcePawn `s2m_advertsystem.inc` so future gameplay modules can plug into the notification bus cleanly.

## Installation
1. Download `s2m-advertsystem-linux.tar.gz` or `s2m-advertsystem-windows.zip` from Releases.
2. Extract `addons/` into `game/csgo/`.
3. Customize `addons/source2mod/configs/s2m_advertsystem/config.json` and run `s2m_advert_reload`.
