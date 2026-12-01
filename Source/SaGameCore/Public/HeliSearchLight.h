#pragma once

// The helicopter searchlight and the police helicopter's gunfire: the part of
// CHeli::ProcessControl (0x6C7050) after CAutomobile::ProcessControl, 0x6C705E..0x6C77EC, and the
// light source of CHeli::PreRender (0x6C5420). gta_sa.exe 1.0 US; docs/notes/aircraft.ru.md.

#include "Collision.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>

namespace sa {

// The CHeli fields this part keeps between steps.
struct HeliSearchLightState {
    bool enabled{};                       // m_bSearchLightEnabled (+0xA11)
    float intensity{};                    // m_fSearchLightIntensity (+0xA00)
    float historyX[6]{}, historyY[6]{};   // +0x9C0 / +0x9D8: one point a second, newest first
    std::uint32_t historyTime{};          // +0x9F0: when historyX[0] was taken
    Vector3 target{};                     // m_vecSearchLightTarget (+0x9F4)
    std::uint32_t lastSightTime{};        // +0xA04: the last time the gunner lost the target
    std::uint32_t nextShotTime{};         // CVehicle +0x504
    std::uint32_t closeTime{};            // +0xA08: renewed while the light stays on the target
};

// What the step reads from the helicopter and the world.
struct HeliSearchLightInputs {
    std::uint32_t timeInMilliseconds{};   // CTimer::m_snTimeInMilliseconds (0xB7CB84)
    std::uint32_t previousTimeInMilliseconds{}; // CTimer::m_snPreviousTimeInMilliseconds (0xB7CB78)
    bool hornJustDown{};                  // CPad::HornJustDown of the driver's pad (pad 1 for PLAYER2)
    std::uint32_t physicalFlags{};        // CPhysical +0x40: 0x20000000 and 0x100 turn the light off
    bool playerNoRain{};                  // CCullZones::PlayerNoRain
    std::uint8_t heliType{};              // +0x3BA: 0x28 police, 0x27 following an entity
    std::int16_t modelId{};               // 497 (polmav) lets its player driver use the horn
    std::uint8_t status{};                // m_nStatus (0 the player drives)
    bool followFlag{};                    // +0x988 bit 1, with a follow entity (+0x41C)
    bool hasFollowEntity{};
    Vector3 followPosition{}, followSpeed{};
    Matrix matrix{};                      // the helicopter
    Vector3 moveSpeed{};
    // CWorld::FindPlayerVehicle: its subtype (3 heli, 4 plane), -1 on foot.
    std::int32_t playerVehicleSubType{-1};
    Vector3 playerEntityPosition{}, playerEntitySpeed{}; // CWorld::FindPlayerEntity
    std::int32_t wantedLevel{};           // CWanted::m_nWantedLevel of the player
    std::uint8_t wantedFlags{};           // CWanted +0x1E (bits 0..2 stop the gunner)
    bool noPolice{};                      // CCullZones::NoPolice
    // CWorld::GetIsLineOfSightClear(gun, target, buildings only).
    std::function<bool(const Vector3&, const Vector3&)> lineOfSightClear;
    // rand() (0x821B1E), called in the executable's order.
    std::function<std::int32_t()> random;
    // CGeneral::GetRandomNumberInRange(0, 1) (0x41BD90) after a shot.
    std::function<float()> randomUnit;
};

struct HeliSearchLightOutputs {
    bool sayPedless{};                    // CAudioEngine::SayPedless(0x34, 0xAE, heli): the player is wanted
    bool fired{};                         // CWeapon::FireOneInstantHitRound(start, end, 20) and
    Vector3 shotStart{}, shotEnd{};       //   ReportWeaponEvent(0x91, 0x1F, heli)
};

// 0x6C705E..0x6C77EC (the FxSystem kill at the start is not this part).
SA_CORE_API HeliSearchLightOutputs ProcessHeliSearchLight(HeliSearchLightState& state, const HeliSearchLightInputs& in);

// CHeli::PreRender 0x6C5459..0x6C54F7: the light shines from matrix * (0, 3.5, -0.3) when it is
// on, its intensity above 0 and the clock in 19..6 (CClock::GetIsTimeInRange(19, 6)).
struct HeliSearchLightSource {
    bool shining{};
    Vector3 source{}, target{};
    float intensity{};
};
SA_CORE_API HeliSearchLightSource HeliSearchLightPreRender(const HeliSearchLightState& state, const Matrix& matrix,
                                                          bool clockInNightRange);

}
