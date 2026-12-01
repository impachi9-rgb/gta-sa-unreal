#pragma once

#include "ColModel.h"
#include "Collision.h"
#include "FollowCamera.h"
#include "SaCoreExport.h"

#include <cstdint>

// Climbing of gta_sa.exe 1.0 US: CTaskSimpleClimb (the ledge search TestForClimb / ScanToGrab
// with its four sphere models, the grab, pull up, stand up, vault and finish stages, the
// camera hooks) and the climb branches of the jump tasks. It runs inside sa::PedJumpTask (the
// climb is a subtask of CTaskComplexJump there); this header holds what the host and tests see
// of it. Ported from the disassembly, gta-reversed served as the map of names; addresses,
// divergences and the host interface are in docs/notes/ped-climb.ru.md.
namespace sa {

class PedJumpTask;
class PedPhysicsWorld;
class AnimBlendAssociation;
struct PedPhysicsState;

// AnimationId values of the climb (ANIM_GROUP_DEFAULT) and the idle it ends with.
namespace climb_anim {
inline constexpr std::int32_t Idle = 3, FallGlide = 121, ClimbJump = 128, ClimbIdle = 129, ClimbPull = 130,
    ClimbStand = 131, ClimbStandFinish = 132, ClimbJumpB = 133, ClimbJump2Fall = 134;
}

// eClimbHeights: m_nHeightForAnim / m_nHeightForPos of CTaskSimpleClimb.
namespace climb_height {
inline constexpr std::int8_t NotReady = 0, Grab = 1, PullUp = 2, StandUp = 3, Finished = 4, Vault = 5,
    FinishedVault = 6;
}

// What the climb reads from other systems (part of PedJumpInputs).
struct PedClimbInputs {
    std::int32_t currArea{};          // CGame::currArea (0xB72914): ledges are searched only at 0
    std::int32_t fatModifier{};       // (int) CStats::GetFatAndMuscleModifier(STAT_MOD_0): ClimbFatModifier
    float speedModifier{1.0f};        // CStats::GetFatAndMuscleModifier(STAT_MOD_1): ClimbSpeedModifier
    std::int32_t animGroup{0x36};     // CPed::m_nAnimGroup, for the IDLE the climb ends with
    bool disablePlayerEnterCar{};     // CPad::bDisablePlayerEnterCar (+0x119), read by GetExitVehicle
};

// CStats::GetFatAndMuscleModifier (0x559AF0) cases STAT_MOD_0 (0x559B0A: 2 above 800 fat, 1
// above 400, else 0) and STAT_MOD_1 (0x559B41: the climb animation speed, at least 0.7).
SA_CORE_API std::int32_t ClimbFatModifier(float fat);
SA_CORE_API float ClimbSpeedModifier(float fat, float muscle);

// The climb fields of the jump tree, laid out as the exe keeps them; entities are
// CollisionWorld indices (-1 for none).
struct PedClimbTaskState {
    // CTaskSimpleJump +0x8..+0x1C: what TestForClimb found at the launch.
    std::int32_t jumpEntity{-1};
    Vector3 jumpPos{};
    float jumpAngle{};
    std::uint8_t jumpSurface{};
    // CTaskSimpleInAir +0x8..+0x18, +0x38: what TestForClimb found while gliding.
    bool inAir{};
    std::int32_t inAirEntity{-1};
    Vector3 inAirPos{};
    float inAirAngle{};
    std::uint8_t inAirSurface{};
    // CTaskSimpleClimb (0x30 bytes).
    bool climbing{};
    bool finished{}, changeAnimation{}, changePosition{}, forceClimb{}, invalidClimb{};
    std::int8_t heightForAnim{}, heightForPos{};
    std::uint8_t surface{};
    std::int8_t fallAfterVault{-1};
    float handholdHeading{};
    Vector3 handholdPos{};
    std::int32_t entity{-1};
    std::uint16_t getToPosCounter{};
    const AnimBlendAssociation* anim{};
};
SA_CORE_API PedClimbTaskState ClimbTaskState(const PedJumpTask& task);

// CPedIntelligence::GetTaskClimb (0x601180) != nullptr: the climb is the simplest active task.
// FollowCameraPed::climbing.
SA_CORE_API bool PedClimbActive(const PedJumpTask* task);

// CTaskSimpleClimb::DeleteAnimCB (0x67A380) on an association.
SA_CORE_API bool IsClimbDeleteCallback(const AnimBlendAssociation& association);

// CTaskSimpleClimb::ms_ClimbColModel (0), ms_StandUpColModel (1), ms_VaultColModel (2) and
// ms_FindEdgeColModel (3) as CreateColModel (0x67A890) builds them.
SA_CORE_API ColModel MakeClimbColModel(int which);

// The climb task's camera hooks for FollowCamera: CTaskSimpleClimb::GetCameraTargetPos
// (0x67A390) and GetCameraStickModifier (0x67A5D0) on the ped the camera follows. Both do
// nothing unless the jump tree's simplest active task is the climb. The stick modifier
// keeps m_nFallAfterVault in the task, as the exe does.
class SA_CORE_API PedClimbCameraHooks : public FollowCameraTaskHooks {
public:
    PedClimbCameraHooks(const PedJumpTask* task, const PedPhysicsState& ped, PedPhysicsWorld& physics)
        : task_(task), ped_(ped), physics_(physics) {}
    void ClimbCameraTargetPos(Vector3& target) override;
    void ClimbCameraStickModifier(float& alpha, float& beta, float& stickAlpha, float& stickBeta) override;

private:
    const PedJumpTask* task_;
    const PedPhysicsState& ped_;
    PedPhysicsWorld& physics_;
};

}
