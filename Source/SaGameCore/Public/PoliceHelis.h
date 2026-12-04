#pragma once

// CHeli::UpdateHelis (0x6C79A0) of gta_sa.exe 1.0 US: when a police (or news) helicopter is
// made for the wanted level, and when one flies away or is dropped. docs/notes/police.ru.md.
// CHeli::GenerateHeli (0x6C6520, where it appears) and the AI that flies it after the player
// (CCarCtrl::FlyAIHeliInCertainDirection 0x429A70, SteerAIHeliAsPoliceHeli 0x42AAD0,
// SteerAIHeliFlyingAwayFromPlayer 0x42ACB0) are in PoliceHeliAI below. The search light cone
// (0x6C58E0) and the shooting of CHeli::ProcessControl are not ported.

#include "SaCoreExport.h"
#include "Collision.h"  // Matrix
#include "TimeCycle.h"  // Vector3

#include <array>
#include <cstdint>
#include <functional>

namespace sa {

// One of CHeli::pHelis[2] (0xC1C964) as UpdateHelis reads and writes it.
struct PoliceHeliSlot {
    bool exists = false;
    std::int32_t handle = -1;          // the host's vehicle
    std::int32_t modelIndex = 0;       // 497 police Maverick, 488 news chopper
    bool wrecked = false;              // +0x40 bit 29
    bool flag42bBit6 = false;          // +0x42B bit 6
    std::uint8_t mission = 0;          // CAutoPilot::m_nCarMission (+0x3BA)
    Vector3 position{};
    float field9A8 = 0.0f, field9B0 = 0.0f;  // set to 100 when sent away
};

struct PoliceHeliInputs {
    std::uint32_t timeInMs = 0;
    std::int32_t helisRequired = 0;    // CWanted::NumOfHelisRequired (0x561FA0)
    bool playerNoRain = false;         // CCullZones::PlayerNoRain (no helicopters under cover)
    std::int32_t currentArea = 0;      // CGame::currArea
    bool policeHelisSwitchedOn = true; // 0x8D338C (CHeli::SwitchPoliceHelis)
    std::int32_t oldWeather = 0, newWeather = 0;  // 19: sandstorm
    bool newsHeliFlag = false;         // 0xB7CB8C (CWanted::UpdateEachFrame)
    bool policeMaverickLoaded = false; // model 497 (0x8E73A4)
    bool newsChopperLoaded = false;    // model 488 (0x8E72F0)
    Vector3 playerCoors{};
    // CHeli::GenerateHeli(player, news) (0x6C6520): the host makes the helicopter and returns its
    // slot state; it goes into the first free slot before the rest of the update looks at it.
    std::function<PoliceHeliSlot(bool news)> generateHeli;
};

struct PoliceHeliActions {
    bool generated = false;            // generateHeli ran
    bool generatedNews = false;
    int generatedSlot = -1;
    std::array<bool, 2> drop{};        // the slot's reference is cleared (a wreck: it flies away first)
    std::array<bool, 2> remove{};      // CWorld::Remove and delete: flying away beyond 170 m
};

class SA_CORE_API PoliceHelis {
public:
    static constexpr std::uint8_t kMissionFlyAway = 42;  // MISSION_HELI_FLY_AWAY_FROM_PLAYER ('*')
    // The host fills the slots' state before and applies the drops and removals after.
    PoliceHeliActions Update(std::array<PoliceHeliSlot, 2>& slots, const PoliceHeliInputs& in);
    std::uint32_t nextGenerationTime = 0;  // 0xC1C960
};

class CrtRandom;

// The fields of a CHeli its AI reads and writes (gta_sa.exe 1.0 US offsets).
struct HeliAi {
    Matrix matrix{};                  // the heli's matrix (+0x14)
    Vector3 moveSpeed{};              // m_vecMoveSpeed (+0x44)
    std::uint16_t randomSeed = 0;     // CEntity::m_nRandomSeed (+0x20)
    std::uint8_t mission = 0;         // CAutoPilot::Mission (+0x3BA): 40 police, 41 news, 42 fly away
    std::uint8_t cruiseSpeed = 0;     // CAutoPilot::CruiseSpeed (+0x3D0)
    std::int8_t speedCheat = 0;       // CAutoPilot::SpeedCheat (+0x3D9)
    std::uint8_t targetReachedDist = 0;  // CAutoPilot::TargetReachedDist (+0x3DF)
    Vector3 targetCoors{};            // CAutoPilot::TargetCoors (+0x3EC)
    bool isRCVehicle = false;         // m_nVehicleFlags.bIsRCVehicle (+0x42C bit 7)
    float health = 1000.0f;           // m_nHealth (+0x4C0)
    float rotorSpeed = 0.0f;          // m_aWheelAngularVelocity[1] (+0x84C)
    float yawControl = 0.0f, pitchControl = 0.0f, rollControl = 0.0f, throttleControl = 0.0f;  // +0x98C..+0x998
    float lowestFlightHeight = 0.0f;  // +0x9A8
    float desiredHeight = 0.0f;       // +0x9AC
    float minHeightAboveTerrain = 0.0f;  // +0x9B0
    bool stopFlyingForAWhile = false; // +0x9B8
};

struct HeliAiWorld {
    std::uint32_t timeInMs = 0;          // CTimer::m_snTimeInMilliseconds (0xB7CB84)
    std::uint32_t previousTimeInMs = 0;  // CTimer::m_snPreviousTimeInMilliseconds (0xB7CB78)
    float timeStep = 1.0f;               // CTimer::ms_fTimeStep (0xB7CB5C)
    Vector3 playerCoors{};               // FindPlayerCoors(-1)
    // CWorld::ProcessLineOfSight(a, b, ..., buildings only, ..., see-through ignored): true and the
    // collision point when a building is between a and b.
    std::function<bool(const Vector3& a, const Vector3& b, Vector3& hit)> lineOfSight;
};

class SA_CORE_API PoliceHeliAI {
public:
    static constexpr std::uint8_t kMissionPolice = 40;
    static constexpr std::uint8_t kMissionNews = 41;
    static constexpr std::uint8_t kMissionFlyAway = 42;
    static constexpr std::uint8_t kMissionLandTouchingDown = 48;
    static constexpr std::int32_t kPoliceMaverick = 497;
    static constexpr std::int32_t kNewsChopper = 488;
    // CHeli::GenerateHeli (0x6C6520): where a police (or news) heli appears around the target and
    // its autopilot. groundZ is CWorld::FindGroundZForCoord (0x569660).
    static HeliAi GenerateHeli(const Vector3& target, bool news, CrtRandom& random,
                               const std::function<float(float x, float y)>& groundZ);
    // CCarCtrl::FlyAIHeliInCertainDirection (0x429A70): the controls toward a direction.
    static void FlyAIHeliInCertainDirection(HeliAi& heli, float orientation, float distance, bool slowDownAtTarget,
                                            const HeliAiWorld& world, CrtRandom& random);
    // CCarCtrl::SteerAIHeliAsPoliceHeli (0x42AAD0): follow the target entity at its position.
    static void SteerAIHeliAsPoliceHeli(HeliAi& heli, const Vector3& target, const HeliAiWorld& world, CrtRandom& random);
    // CCarCtrl::SteerAIHeliFlyingAwayFromPlayer (0x42ACB0).
    static void SteerAIHeliFlyingAwayFromPlayer(HeliAi& heli, const HeliAiWorld& world, CrtRandom& random);
};

}  // namespace sa
