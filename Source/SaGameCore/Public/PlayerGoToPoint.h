#pragma once

#include "PlayerControl.h"
#include "SaCoreExport.h"
#include "TimeCycle.h"

#include <cstdint>

// The player walking to a point under a task instead of the stick: CTaskSimpleGoToPoint
// (0x667CD0, ProcessPed 0x66D710, UpdatePoint 0x645700), CTaskSimpleGoTo::HasCircledTarget
// (0x667A10) and CPlayerPed::SetPlayerMoveBlendRatio (0x60C520), from the gta_sa.exe 1.0 US
// disassembly. CTaskComplexEnterCar's CTaskComplexGoToCarDoorAndStandStill (0x64D440, 0x64A820,
// 0x64D2B0) walks the player to a car door with it. docs/notes/carjack.ru.md.
namespace sa {

// CTaskSimpleGoToPoint's fields.
struct SA_CORE_API GoToPointTask {
    PedMoveState moveState{PedMoveState::Run}; // +0x08 m_moveState
    Vector3 target{};                          // +0x0C m_vecTargetPoint
    float radius{0.5f};                        // +0x18 m_fRadius
    // +0x1C: bits 0..3 the sides of the target the ped has been on (HasCircledTarget), 0x10 the
    // look-at IK is on, 0x20 the IK is to be set up again (UpdatePoint). IK itself is not ported.
    std::uint8_t ikFlags{};
    // +0x20: 1 slow down near the target (SetPlayerMoveBlendRatio with it), 2 stop, 4 the target
    // is reached, 8 the ped must have passed the target, 0x10 do not finish in this frame.
    std::uint8_t flags{};
    Vector3 lastPosition{};                    // +0x24, read only with flag 8

    // The constructor (0x667CD0): moveTowardsTargetPoint is flag 1, mustOvershoot flag 8.
    static GoToPointTask Make(PedMoveState moveState, const Vector3& target, float radius,
                              bool moveTowardsTargetPoint, bool mustOvershoot);
    // UpdatePoint (0x645700): a new target or radius clears the circled sides and asks the IK
    // to be set up again.
    void UpdatePoint(const Vector3& point, float newRadius, bool force);
};

// What ProcessPed reads of the ped besides the player control's own state.
struct GoToPointPed {
    Vector3 position{};        // GetPosition()
    float moveSpeedX{}, moveSpeedY{}; // m_vecMoveSpeed
    bool ignoreHeightCheck{};  // bIgnoreHeightCheckOnGotoPointTask (+0x478 & 0x40)
};

// CTaskSimpleGoTo::HasCircledTarget (0x667A10).
SA_CORE_API bool HasCircledTarget(GoToPointTask& task, const GoToPointPed& ped);

// CPlayerPed::SetPlayerMoveBlendRatio (0x60C520): with a target, twice the flat distance to it,
// at most 2; without one, by the move state (walk 1, run 1.8, sprint 2.5, else 0). Then
// SetRealMoveAnim, as the original.
SA_CORE_API void SetPlayerMoveBlendRatio(PlayerControl& player, const Vector3* target, const Vector3& position,
                                         const PadInput& pad, const PlayerControlInputs& in, PlayerMoveAnims& anims,
                                         PlayerControlOutputs& out);

// CTaskSimpleGoToPoint::ProcessPed (0x66D710) for the player, not ducking (the duck branch,
// CTaskSimpleDuck::ControlDuckMove, is not ported) and with no event scan requested
// (+0x474 & 8 / 0x80, CEventScanner::ScanForEventsNow). It sets the move state (run, or sprint
// with the sprint button), the move blend ratio and the move anims, and the desired heading
// towards the target. Returns true when the task is over (target reached or circled, flag 4,
// or stopped by flag 2). The heading turn and the energy step of CPed / CPlayerPed::ProcessControl
// are separate (PlayerControl::CalculateNewHeading, UpdateSprintEnergy).
SA_CORE_API bool ProcessPlayerGoToPoint(PlayerControl& player, GoToPointTask& task, const GoToPointPed& ped,
                                        const PadInput& pad, const PlayerControlInputs& in, PlayerMoveAnims& anims,
                                        PlayerControlOutputs& out);

}
