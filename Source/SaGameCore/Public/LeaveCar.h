#pragma once

#include "CollisionWorld.h"
#include "SaCoreExport.h"
#include "VehicleOccupantShot.h"

#include <cstdint>

// The player getting out of a car by its speed, from the gta_sa.exe 1.0 US disassembly
// (gta-reversed as the map of names): CPlayerInfo::Process's exit button, CVehicle::CanPedJumpOutCar,
// CTaskComplexLeaveCar's wait and its choice between CTaskSimpleCarGetOut and
// CTaskSimpleCarJumpOut, and what CTaskSimpleCarJumpOut does to the ped. docs/notes/leave-car.ru.md.
namespace sa {

// What CVehicle::CanPedJumpOutCar (0x6D2030) reads of a vehicle. It also runs CanPedStepOutCar
// (through the vtable, StepOutVehicle) and may change the speeds in stepOut.
struct JumpOutVehicle {
    StepOutVehicle stepOut;                // matrix up.z, m_vecMoveSpeed, m_vecTurnSpeed, boat
    std::int32_t vehicleType{};            // m_nVehicleType (+0x590): 0 automobile, 9 bike
    std::int32_t vehicleSubType{};         // m_nVehicleSubType (+0x594): 2 quad, 3 heli, 4 plane
    std::uint32_t lastCollisionTime{};     // m_nLastCollisionTime (+0x3C)
    bool bikePassengerIsSomeoneElse{};     // a bike's m_apPassengers[0] is set and is not the ped
};

// CVehicle::CanPedJumpOutCar (0x6D2030). A bike: the squared ground speed at least 0.07. A plane,
// a heli, or an automobile with up.z under 0.3 that hit something in the last second (timeMs is
// CTimer::m_snTimeInMilliseconds, unsigned arithmetic as the exe): at least 0.1; below that the
// car is slowed towards a stop (turn speed * 0.9, the move speed * 0.9 or towards zero by
// timeStep * 0.016 per step) unless it can already be stepped out of, and false. Any other vehicle:
// the squared ground speed between 0.1 and 0.5, both included (about 15.8 to 35.4 m/s).
SA_CORE_API bool CanPedJumpOutCar(JumpOutVehicle& vehicle, std::uint32_t timeMs, float timeStep);

// CTaskSimpleCarWaitToSlowDown::m_SlowType as CTaskComplexLeaveCar::CreateSubTask (0x641696)
// chooses it: m_bDie or m_bForceGetOut give DontWait; a sensible exit gives StepOrJump to a
// player and Step to anyone else; neither DontWait.
enum class WaitToSlowDownType : std::int32_t { StepOrJump = 0, Step = 1, DontWait = 2 };
SA_CORE_API WaitToSlowDownType LeaveCarWaitType(bool die, bool forceGetOut, bool sensible, bool player);

// CTaskSimpleCarWaitToSlowDown::ProcessPed (0x646AD0) for a driver who is the player (the AI
// driver's autopilot stop is not ported): done once the car can be stepped out of, or with
// StepOrJump jumped out of. noVehicle: the task's vehicle is gone.
SA_CORE_API bool WaitToSlowDownDone(WaitToSlowDownType type, JumpOutVehicle& vehicle, std::uint32_t timeMs,
                                    float timeStep, bool noVehicle = false);

// CTaskComplexLeaveCar::CreateNextSubTask after the wait (0x641B68): CTaskSimpleCarGetOut
// (TASK_SIMPLE_CAR_GET_OUT, 813) when CanPedStepOutCar(false), else CTaskSimpleCarJumpOut (814).
// The door's room checks (IsRoomForPedToLeaveCar) are not part of it.
inline constexpr std::int32_t kTaskCarGetOut = 813, kTaskCarJumpOut = 814;
SA_CORE_API std::int32_t LeaveCarAfterWait(const StepOutVehicle& vehicle);

// CPlayerInfo::Process (0x5702B6..0x5704D0): the exit button while the player is in a vehicle.
struct PlayerExitInputs {
    bool target{};              // CPad::GetTarget: the button is ignored while it is held
    bool canExitCar{true};      // CPed +0x474 & 0x4000000 (bCanExitCar)
    bool blocked{};             // CPed +0x478 & 2
    bool exitJustDown{};        // CPad::ExitVehicleJustDown
    bool exitHeld{};            // CPad::GetExitVehicle
    bool trying{};              // CPlayerInfo::m_bTryingToExitCar (+0xD5) before this frame
    bool inVehicle{true};       // CPed +0x46C & 0x100
    bool busy{};                // CPlayerInfo +0xB0 != 0, a bridge moving up, vehicle status 5 or 6,
                                // or the vehicle's +0x4F8 == 4: the button does nothing
    bool taskAbortable{true};   // the active task's MakeAbortable(ABORT_PRIORITY_URGENT)
    bool boat{};                // m_nVehicleClass (+0x590) == 5: the boat is left at once
    bool statusPlayer{true};    // the vehicle's status (+0x36 & 0xF8) is STATUS_PLAYER
    std::uint32_t timeMs{};     // CTimer::m_snTimeInMilliseconds, for CanPedJumpOutCar
    float timeStep{1.0f};       // CTimer::ms_fTimeStep, for CanPedJumpOutCar
};
struct PlayerExitDecision {
    bool leave{};               // SetTask(CTaskComplexLeaveCar(vehicle, 0, 0, true, false))
    bool trying{};              // m_bTryingToExitCar after this frame
    bool askedJump{};           // CanPedJumpOutCar was called (its changes to the speeds are in vehicle)
};
// CanPedStepOutCar(false) and then CanPedJumpOutCar(ped) are asked of vehicle where the exe asks
// them; the second may slow a crashed car down.
SA_CORE_API PlayerExitDecision DecidePlayerExit(const PlayerExitInputs& in, JumpOutVehicle& vehicle);

// CAutomobile::ProcessControlInputs (0x6AD6CB): the automatic handbrake of a player's car. Not
// while the driver is jumping out; otherwise the exit button held, an arrested driver, or one being
// dragged out or waiting for the car to slow down.
SA_CORE_API bool LeaveCarAutomaticHandbrake(bool hasDriver, bool jumpingOut, bool exitHeld, bool arrested,
                                            bool draggedOutOrWaiting);

// CTaskSimpleCarJumpOut (0x64DD60, 0x647590, 0x64BF00).
namespace car_jump_out {
inline constexpr std::int32_t RollOutLhs = 0x180, RollOutRhs = 0x181; // CAR_rollout_LHS / RHS
inline constexpr float BlendDelta = 8.0f;                             // StartAnim (0x64BF0C)
}
// ComputeAnimID_ToHook (0x647690): the left doors (8, 9) roll out on the right, 10 and 11 left.
SA_CORE_API std::int32_t JumpOutAnim(std::int32_t door);
// ProcessPed (0x64DE40): the anim time after which the ped leaves the vehicle: 0.35 for a bike
// (type 9) or a quad (subtype 2), 0.15 for a plane (subtype 4), else 0.07.
SA_CORE_API float JumpOutLeaveTime(std::int32_t vehicleType, std::int32_t vehicleSubType);
// SetPedPosition (0x647590): while CAR_rollout plays in the seat, the ped's z (just put in the
// seat) moves towards the z CPedPlacement::FindZCoorForPed found, by the anim's time over 0.07
// (0.27 for a bike or a quad), when that z is higher than the ped's. Returns the new z.
SA_CORE_API float JumpOutPulledZ(float pedZ, float groundZ, float animTime, std::int32_t vehicleType,
                                 std::int32_t vehicleSubType);
// ProcessPed (0x64DF1B): the heading the ped leaves with: the vehicle's heading, turned by pi
// (CGeneral::LimitRadianAngle) when the vehicle is upside down (up.z < 0).
SA_CORE_API float JumpOutHeading(float vehicleHeading, float vehicleUpZ);
// ProcessPed (0x64DD93): whether this step decays the task's speed (+0x14, the vehicle's speed
// when the task was made) and adds speed * timeStep to the ped's m_vecAnimMovingShiftLocal.y:
// without the anim, or a bike or quad before 0.7333 s of it, or an automobile (type 0) before 0.45 s.
SA_CORE_API bool JumpOutSpeedDecays(bool hasAnim, float animTime, std::int32_t vehicleType,
                                    std::int32_t vehicleSubType);
// 0x64DDDA: pow(0.96 as a double, CTimer::ms_fTimeStep), the factor of that decay.
SA_CORE_API float JumpOutSpeedDecay(float timeStep);
// The step: speed decays, then the shift gains speed * timeStep (0x64DDEB..0x64DDFD).
SA_CORE_API void JumpOutRollStep(float& speed, float& animShiftY, float timeStep);

// CPedPlacement::FindZCoorForPed (0x616920): two vertical lines from 0.5 above position down to
// 100 below it, at (x, y) and (x + 0.1, y + 0.1), over buildings, vehicles and dummies (the
// caller sets world.ignoreEntity, CWorld::pIgnoreEntity); the higher hit (-100 for a miss)
// plus 1.0 becomes position.z when it is above -99. Returns whether it did.
SA_CORE_API bool FindZCoorForPed(CollisionWorld& world, Vector3& position);

// CVehicle::ProcessOpenDoor (0x6D56C0) for CAR_rollout_LHS / RHS in the car anim groups: shut before
// 0.01 s, fully open after 0.1 s, in between opened to the share of that span when it is further
// than the door is. Negative: the door is left as it is.
SA_CORE_API float RollOutDoorRatio(float animTime, float currentRatio);

}
