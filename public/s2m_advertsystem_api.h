#pragma once

#include <cstddef>
#include <cstdint>

#define S2M_ADVERTSYSTEM_API_INTERFACE "S2MAdvertSystemAPI001"

namespace s2m_advertsystem
{

using ExternalPlaceholderFn = bool (*)(int slot, char* outBuf, size_t bufLen, void* userData);

class IAdvertSystemListener
{
public:
    virtual ~IAdvertSystemListener() = default;

    virtual void OnPromptResponded(int slot, uint64_t steamId, const char* entryId, bool accepted)
    {
        (void)slot; (void)steamId; (void)entryId; (void)accepted;
    }

    virtual void OnPollCompleted(const char* question, const char* winnerLabel, int totalVotes, bool isFeedback)
    {
        (void)question; (void)winnerLabel; (void)totalVotes; (void)isFeedback;
    }

    virtual void OnFeedbackSubmitted(const char* mapName, const char* question, int totalVotes)
    {
        (void)mapName; (void)question; (void)totalVotes;
    }
};

class IAdvertSystemAPI
{
public:
    virtual ~IAdvertSystemAPI() = default;

    virtual int GetApiVersion() const = 0;

    virtual bool SendToast(int slot, const char* title, const char* text, int tone = 1, float durationSec = 6.0f, bool sendChatToo = false) = 0;
    virtual bool BroadcastToast(const char* title, const char* text, int tone = 1, float durationSec = 6.0f, int targetTeam = 0, bool sendChatToo = false) = 0;

    virtual bool SendPill(int slot, const char* badge, const char* title, const char* body, int tone = 1, float durationSec = 6.0f) = 0;
    virtual bool BroadcastPill(const char* badge, const char* title, const char* body, int tone = 1, float durationSec = 6.0f, int targetTeam = 0) = 0;

    virtual bool SendAnnounce(int slot, const char* title, const char* subtitle, int tone = 6, float durationSec = 6.0f, bool useReveal = false) = 0;
    virtual bool BroadcastAnnounce(const char* title, const char* subtitle, int tone = 6, float durationSec = 6.0f, int targetTeam = 0, bool useReveal = false) = 0;

    virtual bool SendPrompt(int slot, const char* entryId, const char* title, const char* text, const char* actionLabel, const char* actionCommand, int tone = 5) = 0;

    virtual bool StartCountdown(int seconds, const char* title, const char* subtitle = "", int tone = 3) = 0;
    virtual bool StopCountdown(bool announce = true) = 0;

    virtual bool StartPoll(const char* question, const char* const* options, int optionCount, int durationSec = 30, int minWinPercent = 0) = 0;
    virtual bool StopPoll(bool announce = true) = 0;

    virtual bool PlayAudioClip(const char* clipId, int targetTeam = 0, int targetSlot = -1) = 0;

    virtual void SetQuietMode(bool enabled) = 0;
    virtual bool IsQuietMode() const = 0;
    virtual bool IsCustomHudConnected() const = 0;
    virtual bool IsPlayerOptedOut(int slot, int category) const = 0;

    virtual void RegisterPlaceholder(const char* token, ExternalPlaceholderFn fn, void* userData = nullptr) = 0;
    virtual bool UnregisterPlaceholder(const char* token) = 0;

    virtual void RegisterListener(IAdvertSystemListener* listener) = 0;
    virtual void UnregisterListener(IAdvertSystemListener* listener) = 0;
};

} // namespace s2m_advertsystem
