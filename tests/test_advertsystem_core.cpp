#include "core/advert_types.h"
#include "core/mini_json.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>

using namespace s2m_advertsystem;

namespace
{

int g_failed = 0;
int g_passed = 0;

#define CHECK(cond)                                                       \
    do                                                                    \
    {                                                                     \
        if (!(cond))                                                      \
        {                                                                 \
            std::printf("FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failed;                                                   \
            return;                                                       \
        }                                                                 \
    } while (0)

void TestMiniJsonAndEnums()
{
    std::string err;
    auto doc = MiniJson::Parse(R"({"id":"vip","weight":3,"ok":true,"tags":["a","b"]})", &err);
    CHECK(err.empty() && doc.IsObject());
    CHECK(doc.Get("id").AsString() == "vip");
    CHECK(doc.Get("weight").AsInt() == 3);
    CHECK(doc.Get("ok").AsBool() == true);
    CHECK(doc.Get("tags").AsArray().size() == 2);

    auto roundTrip = MiniJson::Parse(MiniJson::Stringify(doc, true), &err);
    CHECK(err.empty() && roundTrip.Get("id").AsString() == "vip");
    CHECK(!MiniJson::Parse("{broken", &err).IsObject() && !err.empty());

    // UTF-8, escaped quotes, 64-bit integer precision, float, and deterministic sorted keys
    const std::string richRaw = "\xEF\xBB\xBF" R"({"z_key":"Şifa & \"Çıkış\" \u0041 \uD83D\uDE00","a_steam":76561198012345678,"b_ratio":14.25,"empty":[]})";
    auto rich = MiniJson::Parse(richRaw, &err);
    CHECK(err.empty() && rich.IsObject());
    CHECK(rich.Get("a_steam").AsUInt64() == 76561198012345678ULL);
    CHECK(std::fabs(rich.Get("b_ratio").AsDouble() - 14.25) < 0.0001);
    CHECK(rich.Get("empty").IsArray() && rich.Get("empty").AsArray().empty());
    CHECK(rich.Get("missing").IsNull());

    const std::string compact = MiniJson::Stringify(rich, false);
    const size_t posA = compact.find("\"a_steam\"");
    const size_t posB = compact.find("\"b_ratio\"");
    const size_t posE = compact.find("\"empty\"");
    const size_t posZ = compact.find("\"z_key\"");
    CHECK(posZ != std::string::npos && posA < posB && posB < posE && posE < posZ);

    auto richBack = MiniJson::Parse(compact, &err);
    CHECK(err.empty());
    CHECK(richBack.Get("a_steam").AsUInt64() == 76561198012345678ULL);
    CHECK(richBack.Get("z_key").AsString() == rich.Get("z_key").AsString());

    // Integral constructor coverage across distinct C++ integer types
    JsonValue vU32(uint32_t{42U});
    JsonValue vLong(long{-12345L});
    JsonValue vULong(static_cast<unsigned long>(67890UL));
    JsonValue vLL(static_cast<long long>(-9876543210LL));
    JsonValue vULL(static_cast<unsigned long long>(9876543210ULL));
    JsonValue vBool(true);
    CHECK(vU32.IsInteger() && vU32.AsUInt64() == 42ULL);
    CHECK(vLong.IsInteger() && vLong.AsInt64() == -12345LL);
    CHECK(vULong.IsInteger() && vULong.AsUInt64() == 67890ULL);
    CHECK(vLL.IsInteger() && vLL.AsInt64() == -9876543210LL);
    CHECK(vULL.IsInteger() && vULL.AsUInt64() == 9876543210ULL);
    CHECK(vBool.IsBool() && vBool.AsBool() == true);

    // Non-finite and out-of-range double accessors must return defaults safely
    JsonValue vNan(std::numeric_limits<double>::quiet_NaN());
    JsonValue vInf(std::numeric_limits<double>::infinity());
    JsonValue vNegInf(-std::numeric_limits<double>::infinity());
    JsonValue vHuge(1e30);
    JsonValue vNegHuge(-1e30);
    JsonValue vNegDbl(-5.5);
    JsonValue vPow63(9223372036854775808.0);
    JsonValue vPow64(18446744073709551616.0);
    JsonValue vValidDbl(42.5);
    CHECK(vNan.AsInt(-1) == -1 && vNan.AsInt64(-2) == -2 && vNan.AsUInt64(3) == 3);
    CHECK(vInf.AsInt(-1) == -1 && vInf.AsInt64(-2) == -2 && vInf.AsUInt64(3) == 3);
    CHECK(vNegInf.AsInt(-1) == -1 && vNegInf.AsInt64(-2) == -2 && vNegInf.AsUInt64(3) == 3);
    CHECK(vHuge.AsInt(-1) == -1 && vHuge.AsInt64(-2) == -2 && vHuge.AsUInt64(3) == 3);
    CHECK(vNegHuge.AsInt(-1) == -1 && vNegHuge.AsInt64(-2) == -2 && vNegHuge.AsUInt64(3) == 3);
    CHECK(vNegDbl.AsInt() == -5 && vNegDbl.AsInt64() == -5 && vNegDbl.AsUInt64(77) == 77);
    CHECK(vPow63.AsInt64(-9) == -9 && vPow63.AsUInt64() == 9223372036854775808ULL);
    CHECK(vPow64.AsUInt64(99) == 99);
    CHECK(vValidDbl.AsInt() == 42 && vValidDbl.AsInt64() == 42 && vValidDbl.AsUInt64() == 42);

    // Enum parsing & ToString round-trip (case-insensitive)
    CHECK(ParseVisibility("CombatSafe") == Visibility::CombatSafe);
    CHECK(ParseVisibility("combat_safe") == Visibility::CombatSafe);
    CHECK(ParsePriority("Critical") == Priority::Critical);
    CHECK(static_cast<int>(Priority::Low) == 0);
    CHECK(static_cast<int>(Priority::Normal) == 10);
    CHECK(static_cast<int>(Priority::High) == 20);
    CHECK(static_cast<int>(Priority::Urgent) == 30);
    CHECK(static_cast<int>(Priority::Critical) == 40);

    CHECK(ParseTone("gold") == Tone::Gold);
    CHECK(ParseTone("SUCCESS") == Tone::Ok);
    CHECK(ToString(Tone::Gold) == "Gold");
    CHECK(ParseCategory("announcement") == Category::Announcement);
    CHECK(ToString(Category::Announcement) == "Announcement");
    CHECK(ParseTargetTeam("playing") == TargetTeam::Playing);
    CHECK(ToString(TargetTeam::CT) == "CT");
    CHECK(ParseChannel("toast+chat") == Channel::ToastAndChat);
    CHECK(ToString(Channel::ToastAndChat) == "ToastAndChat");
    CHECK(ParseDismissBehavior("dismiss_forever") == DismissBehavior::DismissForever);
    CHECK(ParseMatchPhase("freeze_time") == MatchPhase::FreezeTime);
    CHECK(ParseSkipReason("Deferred") == SkipReason::Deferred);
    CHECK(ParseHudSlotKind("tracker") == HudSlotKind::Tracker);
    CHECK(ToString(HudSlotKind::Stats) == "Stats");
}

} // namespace

int main()
{
    auto run = [](const char* name, void (*fn)()) {
        const int prevFail = g_failed;
        fn();
        if (g_failed == prevFail)
        {
            ++g_passed;
            std::printf("[PASS] %s\n", name);
        }
        else
        {
            std::printf("[FAIL] %s\n", name);
        }
    };

    run("MiniJsonAndEnums", TestMiniJsonAndEnums);

    std::printf("\nSummary: %d passed, %d failed\n", g_passed, g_failed);
    if (g_failed == 0)
        std::printf("ALL TESTS PASSED\n");
    return g_failed == 0 ? 0 : 1;
}
