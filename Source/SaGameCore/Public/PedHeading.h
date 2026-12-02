#pragma once

// The heading turn of a ped that is not the player (gta_sa.exe 1.0 US, docs/notes/ped-heading.ru.md):
// the first part of CPed::CalculateNewVelocity (0x5E4C50 .. 0x5E4F3D). Every step the current
// heading moves towards the goal by at most m_fHeadingChangeRate degrees per 1/50 s, scaled by a
// per-ped turn factor (+0x564) that ramps from 0.1 to 1 by 0.1 per 1/50 s while the ped keeps
// turning the same way and drops back to 0.1 when the direction flips. A ped of ped type 0 or 1
// (the players) turns with the factor fixed at 1 (PlayerControl::CalculateNewHeading).
// Per-ped state with explicit inputs; nothing is global.

#include "SaCoreExport.h"

#include <cstdint>

namespace sa {

// CPed::m_nMoveState values the turn reads and writes.
namespace pedheadingmove {
constexpr std::int32_t None = 0;
constexpr std::int32_t Still = 1;
constexpr std::int32_t TurnL = 2;
constexpr std::int32_t TurnR = 3;
}

struct PedHeadingState {
    float current{};               // m_fHeadingCurrent (+0x558)
    float goal{};                  // m_fHeadingGoal (+0x55C)
    float turnFactor{0.1f};        // +0x564: the signed share of the rate a step turns by (CPed::CPed: 0.1)
    std::int32_t moveState{pedheadingmove::Still}; // m_nMoveState (+0x534)
};

struct PedHeadingInputs {
    float headingChangeRate{7.5f}; // m_fHeadingChangeRate (+0x560), degrees per 1/50 s
    float timeStep{1.0f};          // CTimer::ms_fTimeStep (0xB7CB5C)
    std::int32_t pedType{4};       // m_nPedType (+0x598)
    bool inAirOrLanding{};         // bIsInTheAir | bIsLanding (+0x46C, 0x600)
    std::int32_t pedState{};       // m_ePedState (+0x530): 0x36 die, 0x37 dead, 0x3F arrested skip
    bool useGunTask{};             // CPedIntelligence::GetTaskUseGun (0x600F70) is not null
    bool fightingTask{};           // CPedIntelligence::GetTaskFighting (0x600F30) is not null
};

// 0x5E4C50 .. 0x5E4F3D (CPedIK::m_fBodyRoll, zeroed at the end, is not kept here).
SA_CORE_API void CalculateNewHeading(PedHeadingState& state, const PedHeadingInputs& in);

// CTaskSimpleAchieveHeading::ProcessPed (0x668060), the test that ends it: the task is done
// when LimitRadianAngle(|heading - current|) is under the tolerance in magnitude.
SA_CORE_API bool HeadingAchieved(float heading, float current, float tolerance);

} // namespace sa
