#pragma once

#include "core/advert_types.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace s2m_advertsystem
{

/// Key-hint entry shown in ambient KeyHints HUD widget or push payloads.
struct KeyHintItem
{
    std::string key;
    std::string label;
};

/// Clickable tile entry shown in QuickGrid (!kisayollar) menu or push payloads.
struct QuickGridTile
{
    std::string id;
    std::string icon;
    std::string title;
    std::string subtitle;
    std::string command;
    Tone tone = Tone::Info;
};

/// Section inside the Welcome or Changelog MOTD menu.
struct MotdSection
{
    std::string title;
    std::string body;
    std::map<std::string, std::string> localized_title;
    std::map<std::string, std::string> localized_body;
};

/// Single release entry inside ChangelogConfig.
struct ChangelogEntry
{
    std::string version;
    std::string date;
    std::string title;
    std::vector<std::string> items;
};

/// General plugin identity, formatting, and operational flags.
struct GeneralConfig
{
    bool enabled = true;
    bool enable_prefix = true;
    std::string prefix = "[gold][Duyuru][default]";
    std::string server_name_override;
    std::string server_domain;
    std::string discord_invite = "discord.gg/sunucunuz";
    std::string website_url;
    std::string default_language = "tr";
    bool skip_bots = true;
    bool quiet_mode = false;
    int snapshot_interval_seconds = 30;
    bool log_to_console = true;
    bool debug = false;
};

/// Panorama CustomhudManager_s2m widget and fallback behavior settings.
struct HudConfig
{
    bool prefer_custom_hud = true;
    bool fallback_to_chat_when_hud_hidden = true;

    bool show_brand_corner = true;
    std::string brand_title = "{SERVERNAME}";
    std::string brand_mode = "CS2";
    std::string brand_meta_template = "{MAP} | {PLAYERS}/{MAXPLAYERS}";

    bool enable_live_ticker = true;
    Visibility ticker_visibility = Visibility::Always;
    int ticker_rotate_seconds = 12;
    std::string ticker_badge = "LIVE";
    std::string ticker_right_template = "{SHORTTIME}";
    std::vector<std::string> ticker_items;

    float default_toast_duration_seconds = 6.0f;
    float default_pill_duration_seconds = 6.0f;
    float default_prompt_duration_seconds = 12.0f;
    bool poll_use_mouse = false;

    bool enable_metric_widget = true;
    Visibility metric_visibility = Visibility::DeadOrSpec;
    std::string metric_eyebrow = "SUNUCU";
    std::string metric_value_template = "{PLAYERS}/{MAXPLAYERS}";
    std::string metric_unit = "oyuncu";
    std::string metric_label = "{MAP}";
    std::string metric_sub_template = "Skor T {SCORE_T} : {SCORE_CT} CT";
    int metric_refresh_seconds = 10;

    bool enable_keyhints_widget = false;
    Visibility keyhints_visibility = Visibility::DeadOrSpec;
    std::string keyhints_title = "KISAYOLLAR";
    std::vector<KeyHintItem> keyhints_items;

    bool enable_quick_grid = true;
    std::string quick_grid_eyebrow = "SUNUCU MERKEZI";
    std::string quick_grid_title = "Hizli Erisim";
    std::string quick_grid_hint = "Bir secenek secin";
    std::vector<QuickGridTile> quick_grid_tiles;
};

/// Anti-fatigue attention budgets, combat safety, and deferred queue limits.
struct BudgetConfig
{
    int max_toasts_per_minute = 4;
    int max_prompts_per_5min = 2;
    int coalesce_window_seconds = 15;
    int combat_safe_seconds = 4;
    int deferred_max_queue_per_player = 6;
    int deferred_default_ttl_seconds = 45;
    int join_flood_guard_seconds = 10;
};

/// Default CS2 SoundEvent names and cooldowns for notification channels.
struct SoundConfig
{
    bool enable_sounds = true;
    int sound_cooldown_seconds = 3;
    std::string default_toast_sound = "UI.ButtonRolloverLarge";
    std::string default_pill_sound = "UI.ButtonRolloverLarge";
    std::string default_announce_sound = "UI.RankUp";
    std::string default_prompt_sound = "UI.ButtonClick";
    std::string default_poll_sound = "UI.ButtonClick";
    std::string default_countdown_tick_sound = "UI.CounterBeep";
    std::string default_countdown_finish_sound = "UI.RoundEnd";
    float default_volume = 0.8f;
    float default_pitch = 1.0f;
};

/// Named audio announcement clip triggered by admins, presets, or push payloads.
struct AudioClipConfig
{
    std::string id;
    std::string sound_event;
    std::string label;
    float volume = 1.0f;
    float pitch = 1.0f;
    std::string chat_text;
    std::string toast_title;
    std::string toast_text;
    Tone tone = Tone::Info;
    TargetTeam team = TargetTeam::All;
    bool bypass_cooldown = false;
};

/// Audio clip library and Workshop .vsndevts precache list.
struct AudioConfig
{
    bool enabled = true;
    float default_volume = 0.8f;
    float default_pitch = 1.0f;
    std::vector<std::string> precache_sound_event_files;
    std::vector<AudioClipConfig> clips;
};

/// Private join welcome briefing and public join/leave notice configuration.
struct WelcomeConfig
{
    bool enabled = true;
    int delay_seconds = 5;
    std::string mode = "toast+chat"; // "toast", "motd", "chat", "toast+chat", "none"
    std::string title = "Hos Geldin {NAME}!";
    std::string message = "{SERVERNAME} sunucusuna hos geldin. !bildirimler ile tercihlerini yonetebilirsin.";
    std::string chat_message = "[gold][Hos Geldin][default] {NAME}, [lime]{MAP}[default] haritasindasin! Yardim icin [yellow]!kisayollar[default].";
    Tone tone = Tone::Ok;
    float duration_seconds = 8.0f;
    std::string sound_event;
    std::string motd_title = "{SERVERNAME} - Hos Geldin";
    std::vector<MotdSection> motd_sections;

    bool public_join_enabled = true;
    std::string public_join_mode = "chat"; // "chat", "toast", "pill", "none"
    std::string public_join_message = "[lime]+ [default]{NAME} [grey]sunucuya katildi.";

    bool public_leave_enabled = true;
    std::string public_leave_mode = "chat"; // "chat", "toast", "pill", "none"
    std::string public_leave_message = "[red]- [default]{NAME} [grey]sunucudan ayrildi.";
};

/// Server changelog versioning and unread join alert settings.
struct ChangelogConfig
{
    bool enabled = true;
    std::string current_version = "1.0.0";
    bool notify_on_join = true;
    int notify_delay_seconds = 10;
    std::string notify_title = "Yeni Guncelleme v{CHANGELOG_VERSION}";
    std::string notify_message = "Yenilikleri gormek icin !yenilikler yazabilirsin.";
    Tone tone = Tone::Gold;
    std::vector<ChangelogEntry> entries;
};

/// Global and per-player targeting, schedule, cap, and visibility rule.
struct DeliveryRule
{
    bool enabled = true;
    Visibility visibility = Visibility::Always;
    bool defer_if_blocked = true;
    int defer_ttl_seconds = 0; // 0 = use BudgetConfig::deferred_default_ttl_seconds
    int min_players = 0;
    int max_players = 0; // 0 = unlimited
    int min_round = 0;
    int max_round = 0; // 0 = unlimited
    std::vector<std::string> maps;
    std::vector<int> days_of_week; // 0=Sunday .. 6=Saturday
    std::string time_window_start; // Local "HH:mm"
    std::string time_window_end;   // Local "HH:mm"
    std::string start_date_utc;    // ISO-8601 UTC
    std::string end_date_utc;      // ISO-8601 UTC
    std::vector<TargetTeam> teams; // Empty = All
    std::string require_permission;
    std::string exclude_permission;
    int min_playtime_minutes = 0;
    int max_playtime_minutes = 0; // 0 = unlimited
    int cooldown_per_player_seconds = 0;
    int max_shows_per_session = 0; // 0 = unlimited
    int max_shows_lifetime = 0;    // 0 = unlimited
    std::string coalesce_key;
};

/// Single scheduled broadcast or interactive CTA prompt entry.
struct BroadcastEntry
{
    std::string id;
    bool enabled = true;
    int weight = 1;
    Category category = Category::Ad;
    Priority priority = Priority::Normal;
    Channel channel = Channel::ToastAndChat;
    Tone tone = Tone::Info;
    std::string title;
    std::string text;
    std::string chat_text;
    std::string badge;
    std::map<std::string, std::string> localized_title;
    std::map<std::string, std::string> localized_text;
    std::map<std::string, std::string> localized_chat_text;
    float duration_seconds = 0.0f; // 0 = channel default
    std::string sound_event;
    bool record_inbox = true;
    std::string action_label;
    std::string action_command;
    DismissBehavior dismiss_behavior = DismissBehavior::Once;
    int snooze_hours = 24;
    DeliveryRule rule;
};

/// Scheduled rotation settings and list of broadcast entries.
struct BroadcastScheduleConfig
{
    bool enabled = true;
    std::string mode = "sequential"; // "sequential" or "weighted_random"
    int interval_seconds = 90;
    int initial_delay_seconds = 20;
    bool skip_when_empty = true;
    std::vector<BroadcastEntry> entries;
};

/// Map/server pulse feedback (!nabiz) and map-end notice configuration.
struct FeedbackConfig
{
    bool enabled = true;
    bool auto_trigger_before_map_end = true;
    int trigger_before_map_end_seconds = 120;
    int duration_seconds = 25;
    std::string question = "Bu harita ve sunucu deneyimini nasil buldun?";
    std::vector<std::string> options = {"Harika", "Iyi", "Orta", "Kotu"};
    bool map_ending_notice_enabled = true;
    int map_ending_notice_seconds = 60;
    std::string map_ending_notice_text = "Harita {TIMELEFT} icinde degisecek!";
    bool post_to_discord = true;
};

/// Discord Webhook HTTP reporting settings.
struct DiscordConfig
{
    bool enabled = false;
    std::string webhook_url;
    std::string bot_username = "S2M AdvertSystem";
    std::string avatar_url;
    bool send_admin_broadcasts = true;
    bool send_poll_results = true;
    bool send_feedback_summaries = true;
    int timeout_seconds = 5;
};

/// Configurable chat/console command names and admin permission node.
struct CommandConfig
{
    std::string admin_permission = "advertsystem.admin";
    std::string adverts = "adverts";
    std::string duyuru = "duyuru";
    std::string pillduyuru = "pillduyuru";
    std::string sesliduyuru = "sesliduyuru";
    std::string gerisayim = "gerisayim";
    std::string anket = "anket";
    std::string oy = "oy";
    std::string nabiz = "nabiz";
    std::string yenilikler = "yenilikler";
    std::string hosgeldin = "hosgeldin";
    std::string inbox = "inbox";
    std::string inbox_alias = "duyurular";
    std::string bildirimler = "bildirimler";
    std::string sessizmod = "sessizmod";
    std::string duyurukapat = "duyurukapat";
    std::string duyuruac = "duyuruac";
    std::string sonrakiduyuru = "sonrakiduyuru";
    std::string kisayollar = "kisayollar";
    std::string advertsystem_reload = "advertsystem_reload";
};

/// One-click preset available inside the Admin Studio menu.
struct QuickPreset
{
    std::string id;
    std::string label;
    Channel channel = Channel::Toast;
    Tone tone = Tone::Info;
    std::string title;
    std::string text;
    std::string badge;
    float duration_seconds = 6.0f;
    int countdown_seconds = 0;
    std::string sound_event;
};

/// Named UTC target timestamp for {COUNTDOWN:<id>} placeholders.
struct CountdownTarget
{
    std::string id;
    std::string label;
    int64_t target_epoch_utc = 0;
    std::string target_utc;
    std::string finished_text = "Simdi!";
};

/// Complete plugin configuration loaded from config.json.
struct AdvertConfig
{
    int schema_version = 1;
    GeneralConfig general;
    HudConfig hud;
    BudgetConfig budget;
    SoundConfig sound;
    AudioConfig audio;
    WelcomeConfig welcome;
    ChangelogConfig changelog;
    BroadcastScheduleConfig broadcasts;
    FeedbackConfig feedback;
    DiscordConfig discord;
    CommandConfig commands;
    std::vector<QuickPreset> quick_presets;
    std::vector<CountdownTarget> countdown_targets;
};

/// Per-player persistent profile stored in players.json keyed by SteamId64.
struct PlayerPersistentProfile
{
    bool hud_enabled = true;
    std::vector<Category> muted_categories;
    bool sounds_muted = false;
    std::string language_override;
    std::vector<std::string> dismissed_ids;
    std::map<std::string, int64_t> snoozed_until_epoch;
    std::map<std::string, int> lifetime_shows;
    std::string last_seen_changelog_version;
    int total_playtime_minutes = 0;
    int session_count = 0;
    int64_t last_seen_epoch = 0;
};

/// Per-item delivery and interaction metrics stored in analytics.json.
struct AnalyticsItemMetrics
{
    int64_t impressions = 0;
    int64_t deferred = 0;
    int64_t clicks = 0;
    int64_t dismisses = 0;
    int64_t opt_outs_after = 0;
    int64_t last_shown_epoch = 0;
};

/// Historical record of a completed poll.
struct PollHistoryEntry
{
    int64_t timestamp_epoch = 0;
    std::string question;
    std::vector<std::string> options;
    std::vector<int> counts;
    int total_votes = 0;
    int winner_index = -1;
    std::string winner_label;
    bool is_feedback = false;
};

/// Historical record of a completed map/server pulse feedback survey.
struct FeedbackHistoryEntry
{
    int64_t timestamp_epoch = 0;
    std::string map_name;
    std::string question;
    std::vector<std::string> options;
    std::vector<int> counts;
    int total_votes = 0;
};

/// Aggregate delivery and interactive metrics persisted in analytics.json.
struct AnalyticsData
{
    int64_t total_deliveries = 0;
    int64_t total_audio = 0;
    int64_t total_polls = 0;
    std::map<std::string, AnalyticsItemMetrics> items;
    std::vector<PollHistoryEntry> poll_history;
    std::vector<FeedbackHistoryEntry> feedback_history;
};

/// Active poll snapshot serialized inside state.json.
struct ActivePollSnapshot
{
    bool active = false;
    std::string question;
    std::vector<std::string> options;
    std::vector<int> counts;
    int total_votes = 0;
    int remaining_seconds = 0;
    bool is_feedback = false;
};

/// Active countdown snapshot serialized inside state.json.
struct ActiveCountdownSnapshot
{
    bool active = false;
    std::string title;
    int remaining_seconds = 0;
    int total_seconds = 0;
};

/// Recent delivery summary serialized inside state.json.
struct DeliveryRecordSnapshot
{
    int64_t timestamp_epoch = 0;
    std::string id;
    Channel channel = Channel::Toast;
    Tone tone = Tone::Info;
    std::string title;
    std::string text;
};

/// Live operational snapshot periodically written to state.json.
struct LiveStateSnapshot
{
    int64_t updated_epoch = 0;
    bool customhud_connected = false;
    bool quiet_mode = false;
    std::string current_map;
    MatchPhase round_phase = MatchPhase::LiveRound;
    int online_players = 0;
    int deferred_queue_size = 0;
    ActivePollSnapshot active_poll;
    ActiveCountdownSnapshot active_countdown;
    std::vector<DeliveryRecordSnapshot> recent_deliveries;
};

/// Parsed payload from s2m_advert_push <json|base64:...>.
struct PushPayload
{
    std::string action;
    std::string title;
    std::string text;
    std::string subtitle;
    std::string badge;
    std::string value;
    Tone tone = Tone::Info;
    float duration_seconds = 6.0f;
    int seconds = 0;
    TargetTeam team = TargetTeam::All;
    int target_slot = -1;
    std::string question;
    std::vector<std::string> options;
    int min_win_percent = 0;
    std::string clip_id;
    bool quiet_mode = false;
    std::vector<KeyHintItem> items;
    std::vector<QuickGridTile> tiles;
};

/// Builds a complete default configuration with bilingual TR+EN broadcasts and presets.
inline AdvertConfig CreateDefaultConfig()
{
    AdvertConfig cfg;

    cfg.hud.ticker_items = {
        "Discord: {DISCORD}",
        "Bildirim tercihlerin icin !bildirimler",
        "Tum kisayollar icin !kisayollar"
    };

    cfg.hud.keyhints_items = {
        KeyHintItem{"!bildirimler", "Bildirim Ayarlari"},
        KeyHintItem{"!inbox", "Son Duyurular"},
        KeyHintItem{"!kisayollar", "Hizli Erisim"}
    };

    cfg.hud.quick_grid_tiles = {
        QuickGridTile{"prefs", "bell", "Bildirimler", "HUD ve ses tercihleri", "bildirimler", Tone::Info},
        QuickGridTile{"inbox", "mail", "Gelen Kutusu", "Son 15 duyuruyu gor", "inbox", Tone::Neutral},
        QuickGridTile{"welcome", "home", "Hos Geldin", "Sunucu rehberi", "hosgeldin", Tone::Ok},
        QuickGridTile{"changelog", "star", "Yenilikler", "Surum v{CHANGELOG_VERSION}", "yenilikler", Tone::Gold},
        QuickGridTile{"poll", "chart", "Aktif Anket", "Canli oylamaya katil", "oy", Tone::Accent},
        QuickGridTile{"feedback", "heart", "Nabiz", "Harita deneyimini oyla", "nabiz", Tone::Warn}
    };

    cfg.audio.clips = {
        AudioClipConfig{
            "attention",
            "UI.ButtonClick",
            "Dikkat Sesi",
            0.9f,
            1.0f,
            "[gold][Duyuru][default] Lutfen ekrandaki mesaji kontrol edin.",
            "Dikkat",
            "Yeni bir sistem bildirimi var.",
            Tone::Warn,
            TargetTeam::All,
            false
        },
        AudioClipConfig{
            "celebration",
            "UI.RankUp",
            "Kutlama Sesi",
            1.0f,
            1.0f,
            "[lime][Etkinlik][default] Tebrikler!",
            "Etkinlik",
            "Sunucu etkinligi basladi!",
            Tone::Gold,
            TargetTeam::All,
            true
        }
    };

    cfg.welcome.motd_sections = {
        MotdSection{
            "Sunucu Kurallari",
            "Saygili iletisim, hilesiz oyun ve takim isbirligi temel kuralimizdir.",
            {{"tr", "Sunucu Kurallari"}, {"en", "Server Rules"}},
            {{"tr", "Saygili iletisim, hilesiz oyun ve takim isbirligi temel kuralimizdir."},
             {"en", "Respectful communication, fair play, and teamwork come first."}}
        },
        MotdSection{
            "Faydali Komutlar",
            "!bildirimler, !inbox, !kisayollar, !yenilikler ve !oy komutlarini kullanabilirsiniz.",
            {{"tr", "Faydali Komutlar"}, {"en", "Useful Commands"}},
            {{"tr", "!bildirimler, !inbox, !kisayollar, !yenilikler ve !oy komutlarini kullanabilirsiniz."},
             {"en", "Use !bildirimler, !inbox, !kisayollar, !yenilikler, and !oy anytime."}}
        }
    };

    cfg.changelog.entries = {
        ChangelogEntry{
            "1.0.0",
            "2026-12-07",
            "Source2Mod AdvertSystem Yayinda",
            {
                "CombatSafe akilli bildirim ve gecikmeli kuyruk sistemi eklendi.",
                "Canli anket (!anket / !oy), geri sayim (!gerisayim) ve !nabiz eklendi.",
                "Oyuncu bildirim tercihleri (!bildirimler) ve gelen kutusu (!inbox) eklendi."
            }
        }
    };

    {
        BroadcastEntry discordAd;
        discordAd.id = "discord_community";
        discordAd.weight = 3;
        discordAd.category = Category::Social;
        discordAd.priority = Priority::Normal;
        discordAd.channel = Channel::ToastAndChat;
        discordAd.tone = Tone::Accent;
        discordAd.title = "Discord Toplulugu";
        discordAd.text = "Turnuvalar ve duyurular icin katil: {DISCORD}";
        discordAd.chat_text = "[gold][Discord][default] Toplulugumuza katil: [lightblue]{DISCORD}[default]";
        discordAd.badge = "TOPLULUK";
        discordAd.localized_title = {{"tr", "Discord Toplulugu"}, {"en", "Discord Community"}};
        discordAd.localized_text = {
            {"tr", "Turnuvalar ve duyurular icin katil: {DISCORD}"},
            {"en", "Join our community for events & updates: {DISCORD}"}
        };
        discordAd.localized_chat_text = {
            {"tr", "[gold][Discord][default] Toplulugumuza katil: [lightblue]{DISCORD}[default]"},
            {"en", "[gold][Discord][default] Join our community: [lightblue]{DISCORD}[default]"}
        };
        discordAd.rule.visibility = Visibility::CombatSafe;
        discordAd.rule.defer_if_blocked = true;
        discordAd.rule.cooldown_per_player_seconds = 180;
        discordAd.rule.coalesce_key = "discord_community";
        cfg.broadcasts.entries.push_back(discordAd);
    }

    {
        BroadcastEntry prefsTip;
        prefsTip.id = "player_preferences_tip";
        prefsTip.weight = 2;
        prefsTip.category = Category::Tip;
        prefsTip.priority = Priority::Normal;
        prefsTip.channel = Channel::Toast;
        prefsTip.tone = Tone::Info;
        prefsTip.title = "Bildirim Tercihleri";
        prefsTip.text = "HUD, ses ve kategori ayarlarini !bildirimler ile ozellestirebilirsin.";
        prefsTip.badge = "IPUCU";
        prefsTip.localized_title = {{"tr", "Bildirim Tercihleri"}, {"en", "Notification Preferences"}};
        prefsTip.localized_text = {
            {"tr", "HUD, ses ve kategori ayarlarini !bildirimler ile ozellestirebilirsin."},
            {"en", "Customize HUD, sound, and category filters anytime with !bildirimler."}
        };
        prefsTip.rule.visibility = Visibility::DeadOrSpec;
        prefsTip.rule.defer_if_blocked = true;
        prefsTip.rule.max_shows_per_session = 2;
        prefsTip.rule.coalesce_key = "player_preferences_tip";
        cfg.broadcasts.entries.push_back(prefsTip);
    }

    {
        BroadcastEntry serverStatus;
        serverStatus.id = "server_status_pill";
        serverStatus.weight = 2;
        serverStatus.category = Category::Info;
        serverStatus.priority = Priority::Normal;
        serverStatus.channel = Channel::Pill;
        serverStatus.tone = Tone::Ok;
        serverStatus.title = "{MAP}";
        serverStatus.text = "{PLAYERS}/{MAXPLAYERS} oyuncu | Kisayollar: !kisayollar";
        serverStatus.badge = "DURUM";
        serverStatus.localized_title = {{"tr", "{MAP}"}, {"en", "{MAP}"}};
        serverStatus.localized_text = {
            {"tr", "{PLAYERS}/{MAXPLAYERS} oyuncu | Kisayollar: !kisayollar"},
            {"en", "{PLAYERS}/{MAXPLAYERS} players | Shortcuts: !kisayollar"}
        };
        serverStatus.rule.visibility = Visibility::FreezeTime;
        serverStatus.rule.defer_if_blocked = false;
        cfg.broadcasts.entries.push_back(serverStatus);
    }

    {
        BroadcastEntry fairPlay;
        fairPlay.id = "fair_play_notice";
        fairPlay.weight = 1;
        fairPlay.category = Category::Announcement;
        fairPlay.priority = Priority::High;
        fairPlay.channel = Channel::Chat;
        fairPlay.tone = Tone::Warn;
        fairPlay.title = "Adil Oyun";
        fairPlay.text = "Saygili iletisim ve temiz oyun icin tesekkurler! Son duyurular: !inbox";
        fairPlay.chat_text = "[gold][Kural][default] Saygili iletisim ve temiz oyun icin tesekkurler! Son duyurular: [yellow]!inbox[default]";
        fairPlay.localized_title = {{"tr", "Adil Oyun"}, {"en", "Fair Play"}};
        fairPlay.localized_text = {
            {"tr", "Saygili iletisim ve temiz oyun icin tesekkurler! Son duyurular: !inbox"},
            {"en", "Thanks for keeping gameplay clean and respectful! History: !inbox"}
        };
        fairPlay.localized_chat_text = {
            {"tr", "[gold][Kural][default] Saygili iletisim ve temiz oyun icin tesekkurler! Son duyurular: [yellow]!inbox[default]"},
            {"en", "[gold][Rule][default] Thanks for keeping gameplay clean! History: [yellow]!inbox[default]"}
        };
        fairPlay.rule.visibility = Visibility::CombatSafe;
        fairPlay.rule.defer_if_blocked = true;
        cfg.broadcasts.entries.push_back(fairPlay);
    }

    cfg.quick_presets = {
        QuickPreset{
            "event_starting",
            "Etkinlik Basliyor",
            Channel::Announce,
            Tone::Gold,
            "Etkinlik Basliyor!",
            "Tum oyuncularin dikkatine: ozel etkinlik birazdan baslayacak.",
            "ETKINLIK",
            8.0f,
            0,
            "UI.RankUp"
        },
        QuickPreset{
            "restart_countdown",
            "30sn Geri Sayim",
            Channel::Toast,
            Tone::Warn,
            "Mac Yeniden Basliyor",
            "30 saniye icinde mac baslayacak.",
            "GERI SAYIM",
            6.0f,
            30,
            "UI.CounterBeep"
        },
        QuickPreset{
            "discord_cta",
            "Discord Daveti",
            Channel::Pill,
            Tone::Accent,
            "Discord'a Katil",
            "Topluluk duyurulari ve destek: {DISCORD}",
            "DISCORD",
            7.0f,
            0,
            ""
        }
    };

    cfg.countdown_targets = {
        CountdownTarget{
            "new_year",
            "Yeni Sezon",
            0,
            "2027-01-01T00:00:00Z",
            "Yeni Sezon Basladi!"
        }
    };

    return cfg;
}

} // namespace s2m_advertsystem
