#if defined _s2m_advertsystem_included
 #endinput
#endif
#define _s2m_advertsystem_included

enum AdvertTone
{
    AdvertTone_Neutral = 0,
    AdvertTone_Info = 1,
    AdvertTone_Ok = 2,
    AdvertTone_Warn = 3,
    AdvertTone_Danger = 4,
    AdvertTone_Accent = 5,
    AdvertTone_Gold = 6
};

enum AdvertCategory
{
    AdvertCategory_Ad = 0,
    AdvertCategory_Info = 1,
    AdvertCategory_Tip = 2,
    AdvertCategory_Event = 3,
    AdvertCategory_Announcement = 4,
    AdvertCategory_Social = 5,
    AdvertCategory_System = 6
};

native bool AdvertSystem_SendToast(int slot, const char[] title, const char[] text, int tone = 1, float duration = 6.0, bool sendChatToo = false);
native bool AdvertSystem_BroadcastToast(const char[] title, const char[] text, int tone = 1, float duration = 6.0, int targetTeam = 0, bool sendChatToo = false);
native bool AdvertSystem_SendPill(int slot, const char[] badge, const char[] title, const char[] body, int tone = 1, float duration = 6.0);
native bool AdvertSystem_BroadcastPill(const char[] badge, const char[] title, const char[] body, int tone = 1, float duration = 6.0, int targetTeam = 0);
native bool AdvertSystem_SendAnnounce(int slot, const char[] title, const char[] subtitle, int tone = 6, float duration = 6.0, bool useReveal = false);
native bool AdvertSystem_StartCountdown(int seconds, const char[] title, const char[] subtitle = "", int tone = 3);
native bool AdvertSystem_StopCountdown(bool announce = true);
native bool AdvertSystem_StartPoll(const char[] question, const char[] opt1, const char[] opt2, const char[] opt3 = "", const char[] opt4 = "", int duration = 30);
native bool AdvertSystem_PlayAudioClip(const char[] clipId, int targetTeam = 0, int targetSlot = -1);
native void AdvertSystem_SetQuietMode(bool enabled);
native bool AdvertSystem_IsQuietMode();
native bool AdvertSystem_IsPlayerOptedOut(int slot, int category);
native bool AdvertSystem_RegisterStaticPlaceholder(const char[] token, const char[] value);

forward void AdvertSystem_OnPromptResponded(int slot, const char[] entryId, bool accepted);
forward void AdvertSystem_OnPollCompleted(const char[] question, const char[] winnerLabel, int totalVotes, bool isFeedback);
forward void AdvertSystem_OnFeedbackSubmitted(const char[] mapName, const char[] question, int totalVotes);

public SharedPlugin __pl_s2m_advertsystem =
{
    name = "s2m-advertsystem",
    file = "s2m-advertsystem.smx",
#if defined REQUIRE_PLUGIN
    required = 1,
#else
    required = 0,
#endif
};
