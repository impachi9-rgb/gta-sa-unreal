import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

REVISION = "afbc26d70675b9138b740b857ffdcaeaa7c5ca7c"
SOURCES = {
    "Weather.cpp": ("Weather.cpp", "4260a7a8a92827e4fdd73cbb6c36741561ceaca8a4bc084c58e09018594b6266"),
    "Weather.h": ("Weather.h", "d335245eac25b434cfdec3e0954afd9df63d6489ef12cfde6b7de164b6fa76c0"),
    "game_sa/Data/Weather.def.h": ("Data/Weather.def.h",
                                   "7f99de9dfc85bf3d36408999f13032eebb1f96861094f41566df33ad94a11a81"),
    "eWeatherType.h": ("Enums/eWeatherType.h", "2bd0248f1f6a89f34a1de0c88840317f9240b8034c85d7dee1635d86c64cf94d"),
}

# Presentation code the core does not port: particles, rain streaks and the hook table.
REMOVED_FUNCTIONS = ("void CWeather::InjectHooks()", "void CWeather::AddRain()",
                     "void CWeather::AddSandStormParticles()", "void CWeather::RenderRainStreaks()")

# Executable correction (0x72B873-0x72B89D): the interpolation multiplies by the stored
# 1/60 constant; gta-reversed divides by 60. The seconds are read as a byte (MOVZX byte
# [0xB70150], bug 347); gta-reversed takes all 16 bits.
INTERPOLATION = ("((float)CClock::GetGameClockSeconds() / 60.f + (float)CClock::GetGameClockMinutes()) / 60.f",
                 "((float)(uint8)CClock::GetGameClockSeconds() * std::bit_cast<float>(0x3C888889u)"
                 " + (float)CClock::GetGameClockMinutes()) * std::bit_cast<float>(0x3C888889u)")

# Initialised data the upstream header reads from the executable image.
INITIALISED = {
    "static inline auto& StreamAfterRainTimer = StaticRef<int32>(0x8D5EAC);": "static inline int32 StreamAfterRainTimer{800};",
    "static inline auto& HeatHazeFXLastMinute = StaticRef<int32>(0x8D6078);": "static inline int32 HeatHazeFXLastMinute{-1};",
}

# Services Weather.cpp reads from other systems; helpers copy the upstream definitions
# they replace (notsa::step_to, notsa::contains, lerp, PI, CGeneral random helpers).
STUB = r'''#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <utility>
using int8 = std::int8_t;
using uint8 = std::uint8_t;
using int16 = std::int16_t;
using uint16 = std::uint16_t;
using int32 = std::int32_t;
using uint32 = std::uint32_t;
#define RH_ScopedClass(...)
#define RH_ScopedCategoryGlobal(...)
#define RH_ScopedInstall(...)
#define ZoneScoped
constexpr float PI = 3.14159f;
template <typename T> T lerp(const T& from, const T& to, float t) { return static_cast<T>(to * t + from * (1.f - t)); }
namespace notsa {
template <typename F> F step_to(F x, F to, F step) {
    if (x == to) return to;
    return x < to ? std::min<F>(to, x + step) : std::max<F>(to, x - step);
}
template <typename Y> bool contains(std::initializer_list<Y> r, const Y& value) {
    return std::find(r.begin(), r.end(), value) != r.end();
}
namespace bugfixes { inline bool GenericCrashing{}; }
}
struct CVector2D;
struct CVector {
    float x{}, y{}, z{};
    CVector() = default;
    CVector(float X, float Y, float Z) : x(X), y(Y), z(Z) {}
    CVector(const CVector2D& v);
    CVector operator+(const CVector& o) const { return {x + o.x, y + o.y, z + o.z}; }
    CVector operator-(const CVector& o) const { return {x - o.x, y - o.y, z - o.z}; }
    CVector operator*(float f) const { return {x * f, y * f, z * f}; }
};
struct CVector2D {
    float x{}, y{};
    CVector2D() = default;
    CVector2D(float X, float Y) : x(X), y(Y) {}
    CVector2D(const CVector& v) : x(v.x), y(v.y) {}
    CVector2D Normalized() const {
        const auto mag = std::sqrt(x * x + y * y);
        return mag > 0.f ? CVector2D{x / mag, y / mag} : CVector2D{1.f, 0.f};
    }
};
inline CVector::CVector(const CVector2D& v) : x(v.x), y(v.y), z(0.f) {}
#include "eWeatherType.h"
struct CrtRandomStub {
    uint32 state{1};
    int Next() { state = state * 214013u + 2531011u; return static_cast<int>((state >> 16) & 0x7FFF); }
};
inline CrtRandomStub g_rand;
struct CGeneral {
    static uint16 GetRandomNumber() { return static_cast<uint16>(g_rand.Next()); }
    static float GetRandomNumberInRange(float min, float max) {
        return lerp<float>(min, max, static_cast<float>(GetRandomNumber()) * (1.0f / 32767.0f));
    }
    static bool RandomBool(float chanceOfTrue) { return GetRandomNumberInRange(0.f, 100.f) <= chanceOfTrue; }
    static bool DoCoinFlip() { return GetRandomNumber() >= 0x7FFF / 2; }
};
struct CClock {
    static inline uint8 hours{}, minutes{};
    static inline uint16 seconds{};
    static uint8 GetGameClockHours() { return hours; }
    static uint8 GetGameClockMinutes() { return minutes; }
    static uint16 GetGameClockSeconds() { return seconds; }
};
struct CTimer {
    static inline uint32 frame{}, time{};
    static inline float step{1.f};
    static uint32 GetFrameCounter() { return frame; }
    static uint32 GetTimeInMS() { return time; }
    static float GetTimeStep() { return step; }
    static bool GetIsCodePaused() { return false; }
};
enum { MODE_RECORD = 0, MODE_PLAYBACK = 1 };
struct CReplay { static inline int Mode{MODE_RECORD}; };
struct CCameraStub {
    CVector position, forward{0.f, 1.f, 0.f};
    const CVector& GetPosition() const { return position; }
    CVector GetForwardVector() const { return forward; }
};
inline CCameraStub TheCamera;
struct CCullZones {
    static inline bool camNoRain{}, playerNoRain{};
    static inline uint32 CurrentFlags_Camera{};
    static bool CamNoRain() { return camNoRain; }
    static bool PlayerNoRain() { return playerNoRain; }
};
struct CGame {
    static inline int32 currArea{};
    static bool CanSeeOutSideFromCurrArea() { return currArea == 0; } // the executable tests currArea == 0
};
constexpr int32 AREA_CODE_NORMAL_WORLD = 0;
struct CPedStub { int32 area{}; int32 GetAreaCode() const { return area; } };
inline CPedStub g_player;
inline CPedStub* FindPlayerPed() { return &g_player; }
inline CVector g_playerCoors;
inline CVector FindPlayerCoors() { return g_playerCoors; }
enum { AE_THUNDER = 0x8D };
struct CAEWeatherAudioEntity {
    static inline int thunders{};
    void AddAudioEvent(int) { thunders++; }
    void Service() {}
};
struct CPadStub { void StartShake(int16, uint8, uint32) {} };
struct CPad { static CPadStub* GetPad(int) { static CPadStub pad; return &pad; } };
struct CColourSetStub { uint16 m_nWaterFogAlpha{}; };
struct CTimeCycle {
    static inline CVector sun;
    static inline CColourSetStub m_CurrentColours;
    static inline int32 m_FogReduction{};
    static CVector GetVectorToSun() { return sun; }
};
struct CSpecialFX { static inline bool bSnapShotActive{}; };
struct CPostEffects {
    static inline int32 m_HeatHazeFXHourOfDayStart{10}, m_HeatHazeFXHourOfDayEnd{19};
    static inline float m_fHeatHazeFXFadeSpeed{0.05f}, m_fHeatHazeFXInsideBuildingFadeSpeed{0.5f};
};
struct CCollision {
    static float DistToLine(const CVector& a, const CVector& b, const CVector& p) {
        const auto l = b - a, q = p - a;
        const auto ll = l.x * l.x + l.y * l.y + l.z * l.z, pl = q.x * l.x + q.y * l.y + q.z * l.z;
        if (pl <= 0.f) return std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
        if (pl >= ll) { const auto d = p - b; return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z); }
        return std::sqrt(std::max(0.f, q.x * q.x + q.y * q.y + q.z * q.z - pl * pl / ll));
    }
};
#include "UpstreamWeather.h"
inline void CWeather::AddRain() {}
'''


def remove_function(text: str, signature: str) -> str:
    start = text.index(signature)
    comment = text.rfind("\n//", 0, start)
    if comment != -1 and text.count("\n", comment, start) == 2:
        start = comment + 1
    depth = 0
    for index in range(text.index("{", start), len(text)):
        depth += {"{": 1, "}": -1}.get(text[index], 0)
        if depth == 0:
            return text[:start] + text[index + 1:]
    raise ValueError(f"Unbalanced braces in {signature}")


def prepare(source: Path, destination: Path) -> None:
    revision = subprocess.check_output(["git", "-C", str(source), "rev-parse", "HEAD"], text=True).strip()
    if revision != REVISION:
        raise ValueError("Review the weather port before changing the pinned upstream revision")
    originals = {}
    for name, (relative, expected) in SOURCES.items():
        raw = (source / "source/game_sa" / relative).read_bytes()
        originals[name] = hashlib.sha256(raw).hexdigest()
        if originals[name] != expected:
            raise ValueError(f"{relative} differs from the reviewed source bytes")
        text = raw.decode("utf-8")
        if name == "Weather.h":
            for before, after in INITIALISED.items():
                if text.count(before) != 1:
                    raise ValueError("Unexpected initialised weather globals; review the oracle adapter")
                text = text.replace(before, after)
            text, count = re.subn(r"static inline auto& (\w+) = StaticRef<(.+?)>\(0x[0-9A-Fa-f]+\);",
                                  r"static inline \2 \1{};", text)
            if count != 42 or "StaticRef" in text:
                raise ValueError("Unexpected upstream globals; review the oracle adapter")
        if name == "Weather.cpp":
            text = text.replace('#include "StdInc.h"', '#include "StdInc.h"\n#include "UpstreamWeather.h"', 1)
            for signature in REMOVED_FUNCTIONS:
                text = remove_function(text, signature)
            if text.count(INTERPOLATION[0]) != 1 or "StaticRef" in text:
                raise ValueError("Unexpected Weather.cpp code; review the oracle adapter")
            text = text.replace(INTERPOLATION[0], INTERPOLATION[1])
        output = destination / ("UpstreamWeather.h" if name == "Weather.h" else name)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(text, encoding="utf-8", newline="\n")
    (destination / "StdInc.h").write_text(STUB, encoding="utf-8", newline="\n")
    for empty in ("Vector.h", "AEWeatherAudioEntity.h", "PostEffects.h", "reversiblebugfixes/Bugs.hpp"):
        (destination / empty).parent.mkdir(parents=True, exist_ok=True)
        (destination / empty).write_text("#pragma once\n", encoding="utf-8", newline="\n")
    (destination / "source-identity.json").write_text(
        json.dumps({"revision": revision, "original_sha256": originals,
                    "adaptation": "Owned header globals with their initialised values, injected clock/timer/camera/"
                                  "zone/random services, particle and hook functions removed, executable "
                                  "interpolation constant; other Weather.cpp algorithms unchanged"},
                   indent=2) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    prepare(args.source.resolve(), args.destination.resolve())
