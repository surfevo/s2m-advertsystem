#pragma once

#include "s2m_advertsystem_api.h"
#include "runtime/advert_runtime.h"

#include <vector>

namespace s2m_advertsystem
{

class AdvertPublicApi final : public IAdvertSystemAPI
{
public:
    void Initialize(AdvertRuntime* runtime);
    void Load();
    void Unload();

    RuntimeListenerCallbacks MakeCallbacks();

    int GetApiVersion() const override { return 1; }

    bool SendToast(int slot, const char* title, const char* text, int tone = 1, float durationSec = 6.0f, bool sendChatToo = false) override;
    bool BroadcastToast(const char* title, const char* text, int tone = 1, float durationSec = 6.0f, int targetTeam = 0, bool sendChatToo = false) override;
    bool SendPill(int slot, const char* badge, const char* title, const char* body, int tone = 1, float durationSec = 6.0f) override;
    bool BroadcastPill(const char* badge, const char* title, const char* body, int tone = 1, float durationSec = 6.0f, int targetTeam = 0) override;
    bool SendAnnounce(int slot, const char* title, const char* subtitle, int tone = 6, float durationSec = 6.0f, bool useReveal = false) override;
    bool BroadcastAnnounce(const char* title, const char* subtitle, int tone = 6, float durationSec = 6.0f, int targetTeam = 0, bool useReveal = false) override;
    bool SendPrompt(int slot, const char* entryId, const char* title, const char* text, const char* actionLabel, const char* actionCommand, int tone = 5) override;

    bool StartCountdown(int seconds, const char* title, const char* subtitle = "", int tone = 3) override;
    bool StopCountdown(bool announce = true) override;

    bool StartPoll(const char* question, const char* const* options, int optionCount, int durationSec = 30, int minWinPercent = 0) override;
    bool StopPoll(bool announce = true) override;

    bool PlayAudioClip(const char* clipId, int targetTeam = 0, int targetSlot = -1) override;

    void SetQuietMode(bool enabled) override;
    bool IsQuietMode() const override;
    bool IsCustomHudConnected() const override;
    bool IsPlayerOptedOut(int slot, int category) const override;

    void RegisterPlaceholder(const char* token, ExternalPlaceholderFn fn, void* userData = nullptr) override;
    bool UnregisterPlaceholder(const char* token) override;
    bool RegisterStaticPlaceholder(const char* token, const char* value);

    void RegisterListener(IAdvertSystemListener* listener) override;
    void UnregisterListener(IAdvertSystemListener* listener) override;

private:
    AdvertRuntime* m_runtime = nullptr;
    std::vector<IAdvertSystemListener*> m_listeners;
};

} // namespace s2m_advertsystem
