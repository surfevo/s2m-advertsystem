#include "api/public_api.h"
#include "ui/hud_bridge.h"

#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModNatives.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

SOURCE2MOD_GLOBALVARS();

namespace s2m_advertsystem
{

namespace
{

AdvertPublicApi* g_pApiSelf = nullptr;

Tone ClampTone(int v)
{
    if (v < 0 || v > static_cast<int>(Tone::Gold)) return Tone::Info;
    return static_cast<Tone>(v);
}

TargetTeam ClampTeam(int v)
{
    if (v < 0 || v > static_cast<int>(TargetTeam::Playing)) return TargetTeam::All;
    return static_cast<TargetTeam>(v);
}

Category ClampCategory(int v)
{
    if (v < 0 || v > static_cast<int>(Category::System)) return Category::Ad;
    return static_cast<Category>(v);
}

cell_t Native_SendToast(SourcePawn::IPluginContext* pCtx, const cell_t* pParams)
{
    if (!g_pApiSelf) return 0;
    char* title = nullptr;
    char* text = nullptr;
    pCtx->LocalToString(pParams[2], &title);
    pCtx->LocalToString(pParams[3], &text);
    return g_pApiSelf->SendToast(pParams[1], title, text, pParams[4], sp_ctof(pParams[5]), pParams[6] != 0) ? 1 : 0;
}

cell_t Native_BroadcastToast(SourcePawn::IPluginContext* pCtx, const cell_t* pParams)
{
    if (!g_pApiSelf) return 0;
    char* title = nullptr;
    char* text = nullptr;
    pCtx->LocalToString(pParams[1], &title);
    pCtx->LocalToString(pParams[2], &text);
    return g_pApiSelf->BroadcastToast(title, text, pParams[3], sp_ctof(pParams[4]), pParams[5], pParams[6] != 0) ? 1 : 0;
}

cell_t Native_SendPill(SourcePawn::IPluginContext* pCtx, const cell_t* pParams)
{
    if (!g_pApiSelf) return 0;
    char* badge = nullptr;
    char* title = nullptr;
    char* body = nullptr;
    pCtx->LocalToString(pParams[2], &badge);
    pCtx->LocalToString(pParams[3], &title);
    pCtx->LocalToString(pParams[4], &body);
    return g_pApiSelf->SendPill(pParams[1], badge, title, body, pParams[5], sp_ctof(pParams[6])) ? 1 : 0;
}

cell_t Native_BroadcastPill(SourcePawn::IPluginContext* pCtx, const cell_t* pParams)
{
    if (!g_pApiSelf) return 0;
    char* badge = nullptr;
    char* title = nullptr;
    char* body = nullptr;
    pCtx->LocalToString(pParams[1], &badge);
    pCtx->LocalToString(pParams[2], &title);
    pCtx->LocalToString(pParams[3], &body);
    return g_pApiSelf->BroadcastPill(badge, title, body, pParams[4], sp_ctof(pParams[5]), pParams[6]) ? 1 : 0;
}

cell_t Native_SendAnnounce(SourcePawn::IPluginContext* pCtx, const cell_t* pParams)
{
    if (!g_pApiSelf) return 0;
    char* title = nullptr;
    char* sub = nullptr;
    pCtx->LocalToString(pParams[2], &title);
    pCtx->LocalToString(pParams[3], &sub);
    return g_pApiSelf->SendAnnounce(pParams[1], title, sub, pParams[4], sp_ctof(pParams[5]), pParams[6] != 0) ? 1 : 0;
}

cell_t Native_StartCountdown(SourcePawn::IPluginContext* pCtx, const cell_t* pParams)
{
    if (!g_pApiSelf) return 0;
    char* title = nullptr;
    char* sub = nullptr;
    pCtx->LocalToString(pParams[2], &title);
    pCtx->LocalToString(pParams[3], &sub);
    return g_pApiSelf->StartCountdown(pParams[1], title, sub, pParams[4]) ? 1 : 0;
}

cell_t Native_StopCountdown(SourcePawn::IPluginContext*, const cell_t* pParams)
{
    if (!g_pApiSelf) return 0;
    return g_pApiSelf->StopCountdown(pParams[1] != 0) ? 1 : 0;
}

cell_t Native_StartPoll(SourcePawn::IPluginContext* pCtx, const cell_t* pParams)
{
    if (!g_pApiSelf) return 0;
    char* q = nullptr;
    char* o1 = nullptr;
    char* o2 = nullptr;
    char* o3 = nullptr;
    char* o4 = nullptr;
    pCtx->LocalToString(pParams[1], &q);
    pCtx->LocalToString(pParams[2], &o1);
    pCtx->LocalToString(pParams[3], &o2);
    pCtx->LocalToString(pParams[4], &o3);
    pCtx->LocalToString(pParams[5], &o4);
    const char* opts[4] = {o1, o2, o3, o4};
    return g_pApiSelf->StartPoll(q, opts, 4, pParams[6], 0) ? 1 : 0;
}

cell_t Native_PlayAudioClip(SourcePawn::IPluginContext* pCtx, const cell_t* pParams)
{
    if (!g_pApiSelf) return 0;
    char* clip = nullptr;
    pCtx->LocalToString(pParams[1], &clip);
    return g_pApiSelf->PlayAudioClip(clip, pParams[2], pParams[3]) ? 1 : 0;
}

cell_t Native_SetQuietMode(SourcePawn::IPluginContext*, const cell_t* pParams)
{
    if (g_pApiSelf) g_pApiSelf->SetQuietMode(pParams[1] != 0);
    return 0;
}

cell_t Native_IsQuietMode(SourcePawn::IPluginContext*, const cell_t*)
{
    return (g_pApiSelf && g_pApiSelf->IsQuietMode()) ? 1 : 0;
}

cell_t Native_IsPlayerOptedOut(SourcePawn::IPluginContext*, const cell_t* pParams)
{
    return (g_pApiSelf && g_pApiSelf->IsPlayerOptedOut(pParams[1], pParams[2])) ? 1 : 0;
}

cell_t Native_RegisterStaticPlaceholder(SourcePawn::IPluginContext* pCtx, const cell_t* pParams)
{
    if (!g_pApiSelf) return 0;
    char* token = nullptr;
    char* value = nullptr;
    pCtx->LocalToString(pParams[1], &token);
    pCtx->LocalToString(pParams[2], &value);
    return g_pApiSelf->RegisterStaticPlaceholder(token, value) ? 1 : 0;
}

const sp_nativeinfo_t g_AdvertNatives[] = {
    {"AdvertSystem_SendToast",                 Native_SendToast},
    {"AdvertSystem_BroadcastToast",            Native_BroadcastToast},
    {"AdvertSystem_SendPill",                  Native_SendPill},
    {"AdvertSystem_BroadcastPill",             Native_BroadcastPill},
    {"AdvertSystem_SendAnnounce",              Native_SendAnnounce},
    {"AdvertSystem_StartCountdown",            Native_StartCountdown},
    {"AdvertSystem_StopCountdown",             Native_StopCountdown},
    {"AdvertSystem_StartPoll",                 Native_StartPoll},
    {"AdvertSystem_PlayAudioClip",             Native_PlayAudioClip},
    {"AdvertSystem_SetQuietMode",              Native_SetQuietMode},
    {"AdvertSystem_IsQuietMode",               Native_IsQuietMode},
    {"AdvertSystem_IsPlayerOptedOut",          Native_IsPlayerOptedOut},
    {"AdvertSystem_RegisterStaticPlaceholder", Native_RegisterStaticPlaceholder},
    {nullptr, nullptr}
};

} // namespace

void AdvertPublicApi::Initialize(AdvertRuntime* runtime)
{
    m_runtime = runtime;
}

void AdvertPublicApi::Load()
{
    g_pApiSelf = this;
    if (g_pSource2ModNatives)
    {
        g_pSource2ModNatives->AddNatives(g_AdvertNatives);
        g_pSource2ModNatives->RegisterLibrary("s2m-advertsystem");
    }
}

void AdvertPublicApi::Unload()
{
    m_listeners.clear();
    if (g_pApiSelf == this) g_pApiSelf = nullptr;
}

RuntimeListenerCallbacks AdvertPublicApi::MakeCallbacks()
{
    RuntimeListenerCallbacks cbs;
    cbs.on_prompt_responded = [this](int slot, uint64_t steamId, const std::string& entryId, bool accepted) {
        for (auto* l : m_listeners)
            if (l) l->OnPromptResponded(slot, steamId, entryId.c_str(), accepted);
        if (g_pSource2ModNatives)
        {
            if (auto* fwd = g_pSource2ModNatives->FindScriptForward("AdvertSystem_OnPromptResponded");
                fwd && fwd->GetFunctionCount() > 0)
            {
                fwd->Call<void>(slot, entryId.c_str(), accepted ? 1 : 0);
            }
        }
    };
    cbs.on_poll_completed = [this](const PollResult& res) {
        for (auto* l : m_listeners)
            if (l) l->OnPollCompleted(res.question.c_str(), res.winner_label.c_str(), res.total_votes, res.is_feedback);
        if (g_pSource2ModNatives)
        {
            if (auto* fwd = g_pSource2ModNatives->FindScriptForward("AdvertSystem_OnPollCompleted");
                fwd && fwd->GetFunctionCount() > 0)
            {
                fwd->Call<void>(res.question.c_str(), res.winner_label.c_str(), res.total_votes, res.is_feedback ? 1 : 0);
            }
        }
    };
    cbs.on_feedback_submitted = [this](const FeedbackHistoryEntry& fb) {
        for (auto* l : m_listeners)
            if (l) l->OnFeedbackSubmitted(fb.map_name.c_str(), fb.question.c_str(), fb.total_votes);
        if (g_pSource2ModNatives)
        {
            if (auto* fwd = g_pSource2ModNatives->FindScriptForward("AdvertSystem_OnFeedbackSubmitted");
                fwd && fwd->GetFunctionCount() > 0)
            {
                fwd->Call<void>(fb.map_name.c_str(), fb.question.c_str(), fb.total_votes);
            }
        }
    };
    return cbs;
}

bool AdvertPublicApi::SendToast(int slot, const char* title, const char* text, int tone, float durationSec, bool sendChatToo)
{
    if (!m_runtime) return false;
    return m_runtime->TriggerToast(title ? title : "", text ? text : "", ClampTone(tone), durationSec, TargetTeam::All, slot, {}, sendChatToo);
}

bool AdvertPublicApi::BroadcastToast(const char* title, const char* text, int tone, float durationSec, int targetTeam, bool sendChatToo)
{
    if (!m_runtime) return false;
    return m_runtime->TriggerToast(title ? title : "", text ? text : "", ClampTone(tone), durationSec, ClampTeam(targetTeam), -1, {}, sendChatToo);
}

bool AdvertPublicApi::SendPill(int slot, const char* badge, const char* title, const char* body, int tone, float durationSec)
{
    if (!m_runtime) return false;
    return m_runtime->TriggerPill(badge ? badge : "", title ? title : "", body ? body : "", ClampTone(tone), durationSec, TargetTeam::All, slot);
}

bool AdvertPublicApi::BroadcastPill(const char* badge, const char* title, const char* body, int tone, float durationSec, int targetTeam)
{
    if (!m_runtime) return false;
    return m_runtime->TriggerPill(badge ? badge : "", title ? title : "", body ? body : "", ClampTone(tone), durationSec, ClampTeam(targetTeam), -1);
}

bool AdvertPublicApi::SendAnnounce(int slot, const char* title, const char* subtitle, int tone, float durationSec, bool useReveal)
{
    if (!m_runtime) return false;
    return m_runtime->TriggerAnnounce(title ? title : "", subtitle ? subtitle : "", ClampTone(tone), durationSec, TargetTeam::All, slot, useReveal);
}

bool AdvertPublicApi::BroadcastAnnounce(const char* title, const char* subtitle, int tone, float durationSec, int targetTeam, bool useReveal)
{
    if (!m_runtime) return false;
    return m_runtime->TriggerAnnounce(title ? title : "", subtitle ? subtitle : "", ClampTone(tone), durationSec, ClampTeam(targetTeam), -1, useReveal);
}

bool AdvertPublicApi::SendPrompt(int slot, const char* entryId, const char* title, const char* text, const char* actionLabel, const char* actionCommand, int tone)
{
    if (!m_runtime) return false;
    return m_runtime->TriggerPrompt(entryId ? entryId : "api_prompt", title ? title : "", text ? text : "",
                                    actionLabel ? actionLabel : "", actionCommand ? actionCommand : "",
                                    ClampTone(tone), DismissBehavior::Once, 24, TargetTeam::All, slot, false);
}

bool AdvertPublicApi::StartCountdown(int seconds, const char* title, const char* subtitle, int tone)
{
    if (!m_runtime) return false;
    return m_runtime->StartCountdown(seconds, title ? title : "", subtitle ? subtitle : "", "API", ClampTone(tone));
}

bool AdvertPublicApi::StopCountdown(bool announce)
{
    if (!m_runtime) return false;
    return m_runtime->StopCountdown(announce);
}

bool AdvertPublicApi::StartPoll(const char* question, const char* const* options, int optionCount, int durationSec, int minWinPercent)
{
    if (!m_runtime || !question) return false;
    PollRequest req;
    req.eyebrow = "CANLI ANKET";
    req.question = question;
    req.duration_seconds = durationSec;
    req.min_win_percent = static_cast<float>(minWinPercent);
    req.started_by = "API";
    if (options && optionCount > 0)
    {
        for (int i = 0; i < optionCount && i < 4; ++i)
        {
            if (options[i] && options[i][0] != '\0')
                req.options.push_back(PollOptionInput{options[i], {}});
        }
    }
    return m_runtime->StartPoll(req, false);
}

bool AdvertPublicApi::StopPoll(bool announce)
{
    if (!m_runtime || !m_runtime->Poll().IsActive()) return false;
    m_runtime->StopPoll(announce);
    return true;
}

bool AdvertPublicApi::PlayAudioClip(const char* clipId, int targetTeam, int targetSlot)
{
    if (!m_runtime || !clipId) return false;
    return m_runtime->PlayAudioClip(clipId, ClampTeam(targetTeam), targetSlot);
}

void AdvertPublicApi::SetQuietMode(bool enabled)
{
    if (m_runtime) m_runtime->SetQuietMode(enabled);
}

bool AdvertPublicApi::IsQuietMode() const
{
    return m_runtime && m_runtime->IsQuietMode();
}

bool AdvertPublicApi::IsCustomHudConnected() const
{
    return m_runtime && m_runtime->Hud() && m_runtime->Hud()->HasCustomhud();
}

bool AdvertPublicApi::IsPlayerOptedOut(int slot, int category) const
{
    if (!m_runtime) return false;
    const auto* st = m_runtime->Slots().GetActive(slot);
    if (!st || st->steam_id64 == 0) return false;
    return m_runtime->Store().IsCategoryMuted(st->steam_id64, ClampCategory(category));
}

void AdvertPublicApi::RegisterPlaceholder(const char* token, ExternalPlaceholderFn fn, void* userData)
{
    if (!m_runtime || !token || !fn) return;
    m_runtime->Formatter().RegisterPlaceholder(
        token,
        [fn, userData](const ServerTextContext&, const PlayerSlotState* slotState, const PlayerPersistentProfile*, bool) -> std::string {
            char buf[256]{};
            const int slot = slotState ? slotState->slot : -1;
            if (fn(slot, buf, sizeof(buf), userData))
                return std::string(buf);
            return {};
        });
}

bool AdvertPublicApi::UnregisterPlaceholder(const char* token)
{
    if (!m_runtime || !token) return false;
    const bool existed = m_runtime->Formatter().HasPlaceholder(token);
    m_runtime->Formatter().UnregisterPlaceholder(token);
    return existed;
}

bool AdvertPublicApi::RegisterStaticPlaceholder(const char* token, const char* value)
{
    if (!m_runtime || !token || token[0] == '\0') return false;
    const std::string val = value ? value : "";
    m_runtime->Formatter().RegisterPlaceholder(token, [val]() { return val; });
    return true;
}

void AdvertPublicApi::RegisterListener(IAdvertSystemListener* listener)
{
    if (!listener) return;
    if (std::find(m_listeners.begin(), m_listeners.end(), listener) == m_listeners.end())
        m_listeners.push_back(listener);
}

void AdvertPublicApi::UnregisterListener(IAdvertSystemListener* listener)
{
    m_listeners.erase(std::remove(m_listeners.begin(), m_listeners.end(), listener), m_listeners.end());
}

} // namespace s2m_advertsystem
