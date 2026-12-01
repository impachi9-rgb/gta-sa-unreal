#pragma once

#include "Blood.h"
#include "Coronas.h"
#include "PointLights.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

// The corona part of CEntity::ProcessLightsForEntity (0x6FC7A0) of gta_sa.exe 1.0 US: the
// 2dfx lights of a drawn entity's model (street lamps, neon, billboards) as coronas.
// docs/notes/lights.ru.md lists the parts not ported (sun glare); the point lights
// (CPointLights::AddLight, docs/notes/point-lights.ru.md) and the light pools on the ground
// (CShadows::StoreStaticShadow) are handed to the caller.
namespace sa::coronas {

// e2dCoronaFlashType.
enum LightFlash : std::uint8_t {
    kFlashDefault = 0,
    kFlashRandom = 1,
    kFlashRandomWhenWet = 2,
    kFlashAnimSpeed4x = 3,
    kFlashAnimSpeed2x = 4,
    kFlashAnimSpeed1x = 5,
    kFlashUnknown = 6,
    kFlashTrafficLight = 7,
    kFlashTrainCrossing = 8,
    kFlashBridge = 9,
    kFlashOnlyRain = 10,
    kFlash5On5Off = 11,
    kFlash6On4Off = 12,
    kFlash4On6Off = 13,
};

// tEffectLight flags (+0x24).
enum LightFlags : std::uint16_t {
    kLightCheckObstacles = 1 << 0,
    kLightFogType = 3 << 1,
    kLightWithoutCorona = 1 << 3,
    kLightOnlyLongDistance = 1 << 4,
    kLightAtDay = 1 << 5,
    kLightAtNight = 1 << 6,
    kLightBlinking1 = 1 << 7,
    kLightOnlyFromBelow = 1 << 8,
    kLightBlinking2 = 1 << 9,
    kLightUpdateHeightAboveGround = 1 << 10,
    kLightCheckDirection = 1 << 11,
    kLightBlinking3 = 1 << 12,
};

// C2dEffect with tEffectLight: the fields the corona part reads.
struct Light2dEffect {
    Vector3 position{};             // +0x00, model space
    std::uint8_t red{}, green{}, blue{}; // +0x10
    float coronaFarClip{};          // +0x14
    float pointLightRange{};        // +0x18
    float coronaSize{};             // +0x1C
    float shadowSize{};             // +0x20, 0: no light pool on the ground
    std::uint16_t flags{};          // +0x24
    std::uint8_t flash{};           // +0x26
    std::uint8_t reflection{};      // +0x27
    std::uint8_t flareType{};       // +0x28
    std::uint8_t shadowColorMultiplier{}; // +0x29
    std::uint8_t shadowZDistance{}; // +0x2A, 0: 15
    std::int8_t offsetX{}, offsetY{}, offsetZ{}; // +0x2B, the direction checkDirection tests
    std::int32_t coronaTexture{kTextureNone};  // +0x30
    std::int32_t shadowTexture{kTextureNone};  // +0x34, the host's index of the shadow texture
};

// The entity fields ProcessLightsForEntity reads.
struct LightEntity {
    Matrix matrix{};
    bool hasMatrix{true};     // m_matrix allocated (else the up test is skipped)
    bool renderDamaged{};
    bool visible{true};
    bool isVehicle{};
    bool renderScorched{};    // vehicles: physicalFlags.bRenderScorched
    bool isObject{};
    bool trainCrossingEnabled{}; // CObject::m_nObjectFlags (+0x140) bit 0x800
    std::int32_t modelIndex{};
    std::uint16_t randomSeed{}; // CEntity::m_nRandomSeed
};

struct LightInputs {
    float dayNightBalance{};      // Light::GetDayNightBalance
    std::uint32_t timeInMs{};     // CTimer::m_snTimeInMilliseconds (0xB7CB84)
    std::uint32_t frameCounter{}; // CTimer::m_FrameCounter (0xB7CB4C)
    float wetRoads{};             // CWeather::WetRoads (0xC81308)
    float rain{};                 // CWeather::Rain (0xC81324)
    float spriteBrightness{};     // CTimeCycle::m_CurrentColours.m_fSpriteBrightness (0xB7C4E4)
    bool laRiotsActiveHere{};     // CGameLogic::LaRiotsActiveHere
    bool bridgeLightsFlashing{};  // CBridge::ShouldLightsBeFlashing
    Vector3 cameraPosition{};
};

// What happened to one effect, for the tests (the shadow calls are not made).
struct LightOutcome {
    bool applyLight{};
    bool applyOnVersion{};
    bool updateCoors{};
};

// A CPointLights::AddLight call of ProcessLightsForEntity (0x6FD105, 0x6FD347), in the arguments'
// order; the direction is zero and the affected entity none in every one of them.
struct PointLightRequest {
    std::uint8_t type{};
    Vector3 position{};
    float range{};
    float red{}, green{}, blue{};
    std::uint8_t fogType{};
};

// The anim flashes of ProcessLightsForEntity's switch (0x6FCB7D, 0x6FCBB4, 0x6FCBD1): effect c
// with kFlashAnimSpeed4x is lit while (c * 0x80 + time) & 0x200, 2x (c * 0x100 + time) & 0x400,
// 1x (c * 0x200 + time) & 0x800. 1 lit, 0 off, -1 for a flash that is not one of the three.
SA_CORE_API std::int32_t AnimFlashLit(std::uint8_t flash, std::uint32_t index, std::uint32_t timeMs);

// Runs the corona registrations of ProcessLightsForEntity for one entity. idBase stands for
// the entity's address the executable adds the effect index to; rand is the C library rand
// the first blink draws. pointLights, when given, receives the point light calls in order;
// shadows the CShadows::StoreStaticShadow calls (0x6FD42C, 0x6FD47C), with id idBase + the effect
// index as the coronas and texture the effect's shadowTexture.
SA_CORE_API void ProcessLightsForEntity(CoronaSink& coronas, const LightEntity& entity,
    std::span<const Light2dEffect> effects, const LightInputs& inputs, std::uint32_t idBase,
    const std::function<std::int32_t()>& rand, LightOutcome* outcomes = nullptr,
    std::vector<PointLightRequest>* pointLights = nullptr, std::vector<StaticShadowStore>* shadows = nullptr);

}
