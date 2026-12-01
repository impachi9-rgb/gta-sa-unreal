#pragma once

#include "AnimManager.h"
#include "PedClimb.h"
#include "PedPhysics.h"
#include "PlayerControl.h"
#include "WaterLevel.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

// The on-foot jump of gta_sa.exe 1.0 US: CTaskComplexJump and the tasks it runs
// (CTaskSimpleJump, CTaskSimpleHitHead, CTaskComplexInAirAndLand with CTaskSimpleInAir and
// CTaskSimpleLand, and after a long fall CTaskSimpleFall and CTaskSimpleGetUp), driven as
// CTaskManager::ManageTasks drives a primary task. Ported from the disassembly; gta-reversed served
// as the map of names. The climb branches run CTaskSimpleClimb (PedClimb.h,
// docs/notes/ped-climb.ru.md). Addresses, divergences and the host interface are in
// docs/notes/ped-jump.ru.md and docs/notes/ped-fall.ru.md (PedFall.h runs the in-air event that
// starts a fall without a jump).
namespace sa {

struct PedDamageWorld;
struct PedReactionWorld;
struct PedReactionProfile;
struct PedResponse;
struct PedWander;
struct PedCombatAttack;
struct PedCombatProfile;

// eTaskType values (CTask::GetTaskType of each vtable).
namespace task_type {
// SimpleGetUp is 0xCD (CTaskSimpleGetUp::GetTaskType, 0x677F70); 0xCE is another task.
inline constexpr std::int32_t PlayerOnFoot = 0, SimpleGetUp = 0xCD, SimpleFall = 0xCF, SimpleJump = 0xD2,
    ComplexJump = 0xD3, InAirAndLand = 0xF0, SimpleInAir = 0xF1, SimpleLand = 0xF2, SimpleClimb = 0xFE,
    HitHead = 0x1F4, Finished = 0x516, ComplexDie = 0xD9, SimpleDie = 0xD4, SimpleDrown = 0xD5,
    ComplexInWater = 0x10C, SimpleSwim = 0x518, FallAndGetUp = 0xD0;
}

// AnimationId values the jump tasks play or look up (group 0, ANIM_GROUP_DEFAULT).
namespace jump_anim {
inline constexpr std::int32_t Walk = 0, Run = 1, Sprint = 2, IdleHbhb1 = 9, IdleTired = 10, KoSkidBack = 26,
    HitWall = 38, JumpLaunch = 116, JumpLaunchR = 117, JumpGlide = 118, JumpLand = 119, FallFall = 120,
    FallGlide = 121, FallLand = 122, FallCollapse = 123, ClimbJump = 128, BikeFallOff = 105, BikeFallR = 106,
    GetUp = 112, GetUpFront = 115, FallBack = 124, FallFront = 125, NoAnimationSet = 191,
    KoShotFront0 = 15, KoShotFront2 = 17, FloorHit = 36, FloorHitF = 39, Drown = 140, DoorLHingeO = 192;
}

// CTaskSimpleSwim::m_nSwimState (eSwimState).
namespace swim_state {
inline constexpr std::int16_t Tread = 0, Sprint = 1, Sprinting = 2, DiveUnderwater = 3, UnderwaterSprinting = 4,
    BackToSurface = 5;
}

// The swim's animations: ANIM_GROUP_SWIM (71, the "swim" block) and the default group's.
namespace swim_anim {
inline constexpr std::int32_t Group = 71, Breast = 311, Crawl = 312, DiveUnder = 313, Under = 314, Glide = 315,
    JumpOut = 316, Tread = 14, Idle = 3, Walk = 0, Run = 1;
}

// CTaskSimpleSwim::ProcessSwimmingResistance (0x68A1D0) as a function of its inputs, so that the
// swim's water physics can be compared with the executable case by case (ped_swim oracle).
// What the function reads of the clump: one sample per association it asks for.
struct SwimAnimSample {
    bool present{};
    float blendAmount{};   // CAnimBlendAssociation +0x18
    float blendDelta{};    // +0x1C
    float currentTime{};   // +0x20
    float totalTime{};     // m_pHierarchy->m_fTotalTime
};
struct SwimResistanceInputs {
    float timeStep{};      // CTimer::ms_fTimeStep
    StepRate rate{};       // not in the exe: the sim-rate shares (HighFpsFixes swimmingMovement, swimPitchRate)
    Vector3 right{}, forward{}; // the ped's matrix
    float mass{};          // CPhysical::m_fMass
    std::uint32_t physicalFlags{}; // CPhysical +0x40, for ApplyMoveForce
    float animShiftX{}, animShiftY{}; // CPed::m_vecAnimMovingShiftLocal
    SwimAnimSample breast, crawl, diveUnder, jumpOut, climbJump; // 0x137, 0x138, 0x139, 0x13C, 0x80
    // CWaterLevel::GetWaterLevel(x, y, z, &level, true, nullptr); false when there is no water.
    std::function<bool(const Vector3&, float&)> waterLevel;
};
struct SwimResistanceState {
    std::int16_t state{};  // CTaskSimpleSwim +0xA m_nSwimState
    float rotationX{};     // +0x24 m_fRotationX
    float stateChanger{};  // +0x34 m_fStateChanger
    Vector3 position{};    // the matrix's position
    Vector3 moveSpeed{};   // CPhysical::m_vecMoveSpeed
};
SA_CORE_API void ProcessSwimmingResistance(SwimResistanceState& s, const SwimResistanceInputs& in);

// CTaskSimpleSwim::ProcessControlInput (0x688A90) on its own, for the swim_control oracle: the
// task's fields in, the same fields out; the context gives the ped, the player's control and pad,
// the camera's front and the time.
struct SwimControlTask {
    bool finishedBlending{}, animBlockRef{};   // +0x8, +0x9
    std::int16_t state{};                      // +0xA m_nSwimState
    float rotationX{}, turningRotationY{}, upperTorsoRotationX{}, aimingRotation{}, stateChanger{}; // +0x24..+0x34
};
struct PedJumpContext;
SA_CORE_API void SwimControlInput(SwimControlTask& task, PedJumpContext& context);

// CPed::m_nPedFlags bits the jump writes besides PedFlag::kIsStanding / kIsInTheAir.
namespace PedFlag {
constexpr std::uint32_t kIsLanding = 0x400;             // [0] bIsLanding
constexpr std::uint32_t kDoBloodyFootprints = 0x10000000; // [0] bDoBloodyFootprints (Blood.h)
constexpr std::uint32_t kKnockedUpIntoAir = 0x10;       // [1] bKnockedUpIntoAir
constexpr std::uint32_t kPushedAlongByCar = 0x8000000;  // [1] bPushedAlongByCar
constexpr std::uint32_t kKnockedOffBike = 0x80000000;   // [1] bKnockedOffBike
constexpr std::uint32_t kIsDrowning = 0x80000;          // [1] bIsDrowning
constexpr std::uint32_t kIsBeingArrested = 0x40;        // [2] bIsBeingArrested
constexpr std::uint32_t kStuckUnderCar = 0x8;           // [3] bStuckUnderCar
}

// eForceClimb, the argument of CTaskComplexJump's constructor. PlayerControlZelda passes 0.
namespace force_climb {
inline constexpr std::int32_t Disable = -1, Ok = 0, Force = 1;
}

// CStats::GetFatAndMuscleModifier(STAT_MOD_2) (0x559AF0, case 0x559BB3): the jump force,
// horizontal launch speed and animation speed multiplier of the player whose stats these are.
SA_CORE_API float JumpStatModifier(float fat, float muscle);

// What the jump tasks read from other systems.
struct PedJumpInputs {
    float timeStep{1.0f};                 // CTimer::ms_fTimeStep
    std::uint32_t timeInMilliseconds{};   // CTimer::m_snTimeInMilliseconds
    bool hasPlayerData{true};             // CPed::m_pPlayerData != nullptr
    float statModifier{1.0f};             // JumpStatModifier(STAT_FAT, STAT_MUSCLE) of that player
    bool megaJumpCheat{};                 // CCheat::m_aCheatsActive[CHEAT_MEGAJUMP] (0x96916C)
    bool allowedInThisDirection{true};    // CGameLogic::IsPlayerAllowedToGoInThisDirection(ped, forward, 5)
    std::int32_t currentEventType{-1};    // CEventHandler::GetCurrentEventType (0x4B8CC0); 0x5D: stuck in air
    bool attached{};                      // CPed::m_pAttachedTo != nullptr
    std::uint32_t frameCounter{};         // CTimer::m_FrameCounter (0xB7CB4C)
    // Not in the exe: this step as a share of a 30 FPS frame (docs/notes/sim-rate.ru.md).
    StepRate rate{};
    // CPad::GetPad(0)->DisablePlayerControls: a ped that is not a player and lies stuck under a
    // vehicle is killed while the player's controls are off (0x67C918).
    bool playerControlsDisabled{};
    bool blood{true}; // CLocalisation::Blood (the US build: on), read by CTaskComplexDie::SayDeathSample
    // The ped's m_pEntityIgnoredCollision (PedPhysicsState::entityIgnoredCollision) when it is a live
    // vehicle (IsVehiclePointerValid 0x6E38F0): CTaskSimpleGetUp keeps the ped down while their
    // collision models touch. model may be null (no contact).
    struct IgnoredVehicle {
        bool valid{};
        std::uint32_t vehicleType{}, vehicleSubType{};
        Matrix matrix;
        ColModel* model{};
    } ignoredVehicle;
    bool inPlayersGroup{};                // CPedGroups::IsInPlayersGroup (0x5F7F10), for the high jump
    PedClimbInputs climb;                 // the ledge search and the climb (PedClimb.h)
    // The water (PedSwim): CWaterLevel queries, the active camera's front for the PC's mouse
    // steering, CStats::GetFatAndMuscleModifier(STAT_MOD_AIR_IN_LUNG), CHEAT_INFINITE_OXYGEN.
    const WaterLevel* water{};
    WaterWaveInputs waterWaves;
    Vector3 cameraFront{0.0f, 1.0f, 0.0f};
    float airInLung{1150.0f};
    bool infiniteOxygenCheat{};
    // ProcessSwimAnims' native CStats call, after its early-return branches.
    std::function<void(bool underwater,bool fast)> updateSwimmingStats;
    float timeCanRunMax{150.f}; // CStats modifier 7 used by swimming's sprint-energy control
};

// The ped and the systems the tasks act on during one task step.
struct PedJumpContext {
    PedPhysicsState& ped;   // matrix, speeds, flags, contact surface, ground normal, rotation, states
    PlayerPedState& player; // m_fAimingRotation (written), m_fMoveBlendRatio (read)
    const PadInput* pad;    // CPlayerPed::GetPadFromPlayer: the player's pad, nullptr for other peds
    AnimBlendClump& clump;
    const AnimManager& anims;
    PedPhysicsWorld& physics; // the collision world and ms_colModelPed1 for the blocked-jump tests
    PedJumpInputs in;
    PlayerControl* control{}; // the player's sprint and energy (ControlButtonSprint), nullptr for NPCs
    PedDamageWorld* damage{}; // what drowning damage reads and writes (PedDamage.h)
    bool slopePitch{};      // output: StartLaunchAnim set CPedIK bSlopePitch (+0x528 |= 8)
    bool deathEvent{};      // output: CTaskSimpleDie added CEventDeath (the ped is dead; its response is the host's)
    bool drowned{};         // output: CTaskSimpleDrown started (CStats STAT_TIMES_DROWNED for the focus player)
    bool jumpLaunched{};    // output: CTaskSimpleJump::Launch ran (its bloody footprints are the host's, Blood.h)
    // output: the last CPed::Say context of the frame (0x162/0x163 climb strain, 0x164 swim gasp,
    // 0x166 high fall, 0x15A a falling ped that is not the player, 0x155..0x157 the death sample),
    // -1 none. The host resets it.
    std::int32_t said{-1};
    float saidProbability{1.0f}; // output: the probability that CPed::Say call passed (0.1 for a flee's scream)
    // output: the frame's CAEPedAudioEntity::AddAudioEvent (58 AE_PED_LAND_ON_FEET_AFTER_FALL,
    // 59 AE_PED_COLLAPSE_AFTER_FALL, 0x77 AE_PED_CRUNCH of a fall death; all at volume 0, speed 1),
    // 0 none. The host resets it.
    std::int32_t pedAudioEvent{};
    float headZ{};          // CPed::GetBonePosition(BONE_HEAD, false).z: the head of the last skinned pose
    // The reactions (PedReactions.h): the services every ped shares, what the events read of
    // this ped, and the ped's default CTaskComplexWander, which a finished flee hands its
    // direction (CTaskComplexSmartFleePoint::SetDefaultTaskWanderDir 0x65BE00). All may be null.
    PedReactionWorld* reactions{};
    const PedReactionProfile* profile{};
    PedWander* defaultWander{};
    // output: CPed::m_fHeadingChangeRate as a multiple of the stats' rate (CTaskSimpleAchieveHeading
    // scales it while it turns the ped and restores it when done).
    float headingRateMultiplier{1.0f};
    // The fight (PedCombat.h): the ped's TASK_SECONDARY_ATTACK and what the combat tasks read of
    // the ped. Without them a CTaskComplexKillPedOnFoot response makes no tree.
    PedCombatAttack* combat{};
    const PedCombatProfile* combatProfile{};
};

enum class PedJumpStatus : std::uint8_t {
    Running,        // the task tree lives on
    Finished,       // ManageTasks deleted the task: the default task (PlayerOnFoot) resumes next frame
    FallNotPorted,  // no longer returned: the tree goes on into CTaskSimpleFall and CTaskSimpleGetUp
};

// The task tree for tests and hosts: the fields of each live task, the way the exe lays them out.
struct PedJumpTaskState {
    std::int32_t root{-1};        // CTaskComplexJump, or the in-air event's CTaskComplexInAirAndLand
    std::vector<std::int32_t> chain; // the types from the root to the leaf
    std::int32_t subTask{-1};     // the root's subtask type, -1 for none
    std::int32_t leaf{-1};        // the simple task at the end of the tree, -1 for none
    std::int32_t forceClimb{};    // CTaskComplexJump +0xC
    bool usePlayerLaunchForce{};  // +0x10
    // CTaskSimpleJump
    bool jumpFinished{}, jumpBlocked{}, climbJump{}, launchAnimStarted{}, canClimb{}, highJump{};
    const AnimBlendAssociation* jumpAnim{};
    // CTaskSimpleHitHead
    bool hitHeadFinished{};
    const AnimBlendAssociation* hitHeadAnim{};
    // CTaskComplexInAirAndLand
    bool usingJumpGlide{}, usingFallGlide{}, invalidClimb{};
    // CTaskSimpleInAir
    std::uint8_t inAirFlags{};    // bit 0 jump glide, 1 fall glide, 2 climb jump
    const AnimBlendAssociation* inAirAnim{};
    float minZSpeed{};
    std::int32_t processCounter{};
    std::uint32_t timerStart{}, timerInterval{};
    bool timerStarted{}, timerStopped{};
    // CTaskSimpleLand
    std::int32_t landAnimId{-1};
    bool landFinished{}, landNoAnimation{}, landPedNotUpdated{};
    const AnimBlendAssociation* landAnim{};
    // CTaskSimpleFall
    bool fallFinished{};
    std::int32_t fallAnimId{-1}, fallAnimGroup{};
    const AnimBlendAssociation* fallAnim{};
    std::int32_t fallTotalDownTime{};
    std::uint32_t fallCurrentDownTime{};
    // CTaskComplexFallAndGetUp
    std::int32_t fallAndGetUpAnimId{-1}, fallAndGetUpAnimGroup{}, fallAndGetUpDownTime{};
    // CTaskSimpleGetUp
    bool getUpGotUp{}, getUpFinished{};
    const AnimBlendAssociation* getUpAnim{};
};

// Identifies the callbacks the tasks put on associations (std::function::target).
enum class JumpCallback : std::uint8_t {
    None, Other, JumpFinish, InAirDelete, LandFinish, HitHeadFinish, FallFinish, GetUpFinish
};
SA_CORE_API JumpCallback IdentifyJumpCallback(const AnimBlendAssociation& association);

namespace jumptask {
struct Complex;
}
class PedIntelligence;

// The tag of the CTaskComplexInAirAndLand(false, false) that CEventHandler::ComputeEventResponseTask
// (0x4C3A79) makes for an in-air event.
struct PedInAirResponse {};
// The tag of the CTaskComplexInWater that CEventHandler::ComputeInWaterResponse makes.
struct PedInWaterResponse {};
// The CTaskComplexDie that CEventHandler::ComputeDamageResponse (0x4C0170) makes for fatal damage.
struct PedDieResponse {
    std::int32_t weapon{};
    std::int32_t animGroup{};
    std::int32_t animId{};
    float blendDelta{4.0f};
    float speed{1.0f};
};

// The CTaskComplexFallAndGetUp(animId, animGroup, downTime) (0x6786C0) that
// CEventHandler::ComputeDamageResponse (0x4C070B) makes for a ped a vehicle knocked down.
struct PedFallAndGetUpResponse {
    std::int32_t animId{};
    std::int32_t animGroup{};
    std::int32_t downTime{};
};

// One task tree in a CTaskManager primary slot: CTaskComplexJump (TASK_PRIMARY_PRIMARY), or the
// in-air event's CTaskComplexInAirAndLand (TASK_PRIMARY_EVENT_RESPONSE_TEMP). Not copyable or
// movable: the associations' callbacks point at its subtasks.
class SA_CORE_API PedJumpTask {
public:
    // new CTaskComplexJump(forceClimb) (0x67A030) and CTaskManager::SetTask(task,
    // TASK_PRIMARY_PRIMARY) (0x681AF0): AddSubTasks creates the CTaskSimpleJump.
    explicit PedJumpTask(PedJumpContext& context, std::int32_t forceClimb = force_climb::Ok,
        bool usePlayerLaunchForce = false);
    // new CTaskComplexInAirAndLand(false, false) (0x678C80) set in a slot: AddSubTasks creates the
    // CTaskSimpleInAir. PedIntelligence makes these for in-air events.
    PedJumpTask(PedJumpContext& context, PedInAirResponse);
    // new CTaskComplexDie(...) set in TASK_PRIMARY_EVENT_RESPONSE_NONTEMP: CreateFirstSubTask
    // makes the CTaskSimpleDie.
    PedJumpTask(PedJumpContext& context, const PedDieResponse& die);
    PedJumpTask(PedJumpContext& context, PedInWaterResponse);
    // new CTaskComplexFallAndGetUp(...) set in TASK_PRIMARY_PHYSICAL_RESPONSE: CreateFirstSubTask
    // makes the CTaskSimpleFall.
    PedJumpTask(PedJumpContext& context, const PedFallAndGetUpResponse& fall);
    // The task CEventHandler made for a reaction event (PedReactions.h), set in
    // TASK_PRIMARY_EVENT_RESPONSE_TEMP or _NONTEMP.
    PedJumpTask(PedJumpContext& context, const PedResponse& response);
    // The swim of a CTaskComplexInWater tree, for the host's drawing and camera (nullptr for none):
    // m_nSwimState, the tilt (m_fRotationX, m_fTurningRotationY) and the torso (ApplyRollAndPitch).
    struct SwimState {
        std::int16_t state{};
        float rotationX{}, turningRotationY{}, upperTorsoRotationX{}, aimingRotation{};
    };
    bool Swim(SwimState& out) const;
    ~PedJumpTask();
    PedJumpTask(const PedJumpTask&) = delete;
    PedJumpTask& operator=(const PedJumpTask&) = delete;

    // One CTaskManager::ManageTasks pass (0x681C10) with this task as the active primary task.
    PedJumpStatus Process(PedJumpContext& context);

    PedJumpStatus Status() const { return status_; }
    PedJumpTaskState State() const;
    // The root's type (GetActiveTask()->GetTaskType() while this tree is the active one), -1 once deleted.
    std::int32_t Type() const;
    // The type of a jump tree, what PlayerControlInputs::activeTaskType reads during a jump.
    static constexpr std::int32_t kType = task_type::ComplexJump;

private:
    friend class PedIntelligence;
    friend struct PedClimbAccess;
    std::unique_ptr<jumptask::Complex> root_;
    PedJumpStatus status_{PedJumpStatus::Running};
};

}
