#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <span>

// The player's gang as gta_sa.exe 1.0 US runs it (docs/notes/player-group.ru.md): the recruit
// and command keys (CPlayerPed::ProcessGroupBehaviour 0x60D350), recruiting a ped
// (MakeThisPedJoinOurGroup 0x60C840, GiveWeaponWhenJoiningGang 0x5E8BE0), the orders
// (TellGroupToStartFollowingPlayer 0x60A1D0, DisbandPlayerGroup 0x60A0A0), the follower's task
// (CTaskComplexGangFollower 0x65ED40, 0x662A10, 0x665E00, 0x666160 with the formation tables
// of 0x694850), the passengers' response when the leader drives off
// (CGroupEventHandler::ComputeResponseLeaderEnteredCar 0x5F8900) and the attack order
// (PlayerWantsToAttack 0x60CC50, FindPedToAttack 0x60C5F0, PlayerGaveCommand_Attack 0x5F7CC0).
// The membership itself is PedGroups.h; this file holds what the player's ped and the
// follower tasks compute. Each function takes its state and inputs explicitly.
namespace sa {

// Speech contexts these functions say (eGlobalSpeechContext).
namespace group_speech {
constexpr std::int16_t kDrugsRefused = 0x52;          // a drugged-up ped asked to join
constexpr std::int16_t kGangJoinRefuse = 0x7D;        // the gang is full
constexpr std::int16_t kGangJoinAccept = 0x7E;
constexpr std::int16_t kGangRecruit = 0x7F;           // the player's line before the answer
constexpr std::int16_t kOrderAttackMany = 0x93;       // PlayerGaveCommand_Attack, gang target
constexpr std::int16_t kOrderAttackSingle = 0x94;     // ... any other non-Grove target
constexpr std::int16_t kOrderDisbandMany = 0x95;
constexpr std::int16_t kOrderDisbandOne = 0x96;
constexpr std::int16_t kOrderFollowFarMany = 0x97, kOrderFollowFarOne = 0x98;
constexpr std::int16_t kOrderFollowNearMany = 0x99, kOrderFollowNearOne = 0x9A;
constexpr std::int16_t kOrderFollowVNearMany = 0x9B, kOrderFollowVNearOne = 0x9C;
constexpr std::int16_t kOrderWaitMany = 0x9F, kOrderWaitOne = 0xA0;
constexpr std::int16_t kFollowerArrived = 0x5A;       // CTaskComplexGangFollower::CreateNextSubTask
}

constexpr std::int32_t kPedTypeGang2 = 8;             // PED_TYPE_GANG2, the Grove Street Families

// CPlayerPedData's group fields.
struct PlayerGroupControl {
    std::uint16_t forwardTimer{};    // +0x8A: ms the recruit / follow key (GROUP_CONTROL_FWD) is held
    std::uint16_t backTimer{};       // +0x88: ms the wait key (GROUP_CONTROL_BACK) is held
    bool groupStuffDisabled{};       // +0x34 & 0x100 (SET_PLAYER_GROUP_RECRUITMENT? in the scripts)
    bool alwaysFollow{};             // +0x34 & 0x200 (ForceGroupToAlwaysFollow 0x60C7C0)
    bool neverFollow{};              // +0x34 & 0x400 (ForceGroupToNeverFollow 0x60C800)
};

// What ProcessGroupBehaviour reads besides the control state.
struct GroupBehaviourInputs {
    bool inVehicle{};                // CWorld::FindPlayerVehicle(-1, false) != null
    bool forwardDown{};              // CPad::GetGroupControlForward (0x541190)
    bool backDown{};                 // CPad::GetGroupControlBack (0x5411B0)
    float timeStep{1.f};             // CTimer::ms_fTimeStep (0xB7CB58)
    // The target: CPed::m_pTargetedObject (+0x71C), else with the mouse 3rd-person camera
    // (0xB6EC2E) CPlayerPed::m_pPlayerTargettedPed (+0x79C). -1 for none.
    std::int32_t target{-1};
    bool targetIsPed{};              // the entity type (+0x36 & 7) is ENTITY_TYPE_PED
    std::int32_t targetPedType{};    // CPed::m_nPedType (+0x598)
    bool recruitCheat{};             // FUN_00609380: WannaBeInMyGang, NoOneCanStopUs or RocketMayhem
    std::uint32_t frameCounter{};    // CTimer::m_FrameCounter (0xB7CB4C)
    std::int32_t wantedLevel{};      // FindPlayerPed()->m_pPlayerData->m_pWanted->m_nWantedLevel
};

struct GroupBehaviourActions {
    // In the order the executable makes them.
    bool disbandOnForward{};         // DisbandPlayerGroup from the forward key (counter == 1200)
    std::int8_t forwardOrder{-1};    // TellGroupToStartFollowingPlayer(follow 1, say 1, 0); -1 none
    std::int32_t forwardRecruit{-1}; // MakeThisPedJoinOurGroup(target) on the forward key
    bool disbandOnBack{};            // DisbandPlayerGroup from the wait key (counter >= 1200)
    std::int8_t backOrder{-1};       // TellGroupToStartFollowingPlayer(0, 1, 0) on the wait key
    std::int32_t backRecruit{-1};    // MakeThisPedJoinOurGroup(target) on the wait key (a Grove ped)
    // Every 32nd frame the Grove peds hate (1) or stop hating (0) the cops by the wanted level
    // (CAcquaintance::SetAsAcquaintance / ClearAsAcquaintance(4, PedFlag(COP))); -1 not this frame.
    std::int8_t groveHateCops{-1};
};

// CPlayerPed::ProcessGroupBehaviour (0x60D350). The counters take ftol(timeStep * 0.02 * 1000)
// a step as a 16-bit add; the forward key disbands only on exactly 1200 ms (an executable quirk:
// the sum rarely meets it), the wait key from 1200 ms on.
SA_CORE_API GroupBehaviourActions ProcessGroupBehaviour(PlayerGroupControl& control, const GroupBehaviourInputs& in);

// What MakeThisPedJoinOurGroup reads.
struct JoinGroupInputs {
    bool druggedUp{};                // CPed::bDruggedUp
    bool killingOnFoot{};            // FindActiveTaskByType(1000, TASK_COMPLEX_KILL_PED_ON_FOOT)
    std::int32_t pedType{};
    bool recruitCheat{};             // FUN_00609380
    bool alreadyMember{};            // CPedGroupMembership::IsMember of the player's group
    std::int32_t maxFromRespect{};   // CStats::FindMaxNumberOfGroupMembers (0x559A50)
    std::uint8_t scriptLimit{};      // CPlayerPedData +0x43 (SET_SCRIPT_LIMIT_TO_GANG_SIZE)
    float cityUnlocked{};            // CStats::GetStatValue(0xB5): 1 or 2 allow nobody
    std::int32_t followers{};        // CountMembersExcludingLeader of the player's group
};

enum class JoinGroupOutcome : std::uint8_t {
    None,       // not asked: a member already, fighting on foot, or no Grove ped without a cheat
    Drugged,    // the ped says no (0x52) and nothing else happens
    Refused,    // the player says 0x7F, the ped 0x7D and gets CEventDontJoinPlayerGroup
    Joined,     // the player says 0x7F and 0x7E; the ped joins (see JoinGroupResult)
};

struct JoinGroupResult {
    JoinGroupOutcome outcome{JoinGroupOutcome::None};
    std::int32_t limit{};            // min(respect limit, script limit), 0 out of Los Santos
};

// CPlayerPed::MakeThisPedJoinOurGroup's decision (0x60C840). For Joined the executable then
// removes the ped from its old group, gives it CTaskComplexBeInGroup(player group) through
// CEventScriptCommand, AddFollower, CPedGroup::Process, GiveWeaponWhenJoiningGang, adds
// CEventNewGangMember to the group, clears bDrownsInWater, IncrementStat(0xEE, 1),
// DisplayScriptStatUpdateMessage(1, 0x150, 1), a friendly entity blip (scale 2, the HUD colour
// at 0x8D1345..0x8D135D, cleared on death) and sets the membership's separation range to 120.
SA_CORE_API JoinGroupResult MakeThisPedJoinOurGroup(const JoinGroupInputs& in);
constexpr float kPlayerGroupSeparationRange = 120.f; // 0x86C6C0 into membership +0x24
constexpr std::uint16_t kStatGangMembersRecruited = 0xEE;
constexpr std::uint16_t kStatCityUnlocked = 0xB5;

// CPed::GiveWeaponWhenJoiningGang (0x5E8BE0): an unarmed ped without a delayed weapon gets
// GiveDelayedWeapon(type, 200) and makes its slot current: AK-47 (30) with NoOneCanStopUs,
// else the rocket launcher (35) with RocketMayhem, else the pistol (22). 0 for nothing.
struct JoinWeapon {
    std::int32_t type{};
    std::int32_t ammo{};
};
SA_CORE_API JoinWeapon GiveWeaponWhenJoiningGang(bool unarmed, bool hasDelayedWeapon, bool noOneCanStopUs,
                                                 bool rocketMayhem);

// CPlayerPed::DisbandPlayerGroup (0x60A0A0): the line to say (0 none), then
// RemoveAllFollowers(true), which keeps mission peds (m_nCreatedBy == 2, 0x5FB190).
SA_CORE_API std::int16_t DisbandSpeech(std::int32_t followers);

// CPlayerPed::TellGroupToStartFollowingPlayer (0x60A1D0).
struct FollowOrderInputs {
    bool follow{};                   // arg0: follow (1) or wait (0)
    bool say{};                      // arg1
    bool evenWithoutMembers{};       // arg2
    std::int32_t followers{};
    float furthestMember{};          // CPedGroup::FindDistanceToFurthestMember (0x5FB010)
};
struct FollowOrderResult {
    bool applied{};                  // m_bMembersEnterLeadersVehicle = follow, allocator RANDOM (5)
    bool gather{};                   // follow: the CEventPlayerCommandToGroup(GATHER) to the group
    std::int16_t speech{};           // 0 none
};
SA_CORE_API FollowOrderResult TellGroupToStartFollowingPlayer(const PlayerGroupControl& control,
                                                              const FollowOrderInputs& in);

// CPedGroup::FindDistanceToFurthestMember (0x5FB010): 3D, from 0, over slots 0..6.
SA_CORE_API float FindDistanceToFurthestMember(const Vector3& leader, std::span<const Vector3> followers);

// The formation of CTaskComplexGangFollower (0x694850 fills 0xC196E8 at start-up): eight 2D
// offsets in world axes while the leader stands, eight in the leader's axes while it moves.
struct GangFormation {
    std::array<std::array<float, 2>, 8> standing{};  // 0xC196E8
    std::array<std::array<float, 2>, 8> moving{};    // 0xC19728
    float spacing{1.f};                               // 0xC19768
};
SA_CORE_API const GangFormation& GangFollowerFormation();

// The leader as the follower's task reads it.
struct GangLeaderView {
    Vector3 position{};              // GetPosition (matrix +0x30 or the placement)
    Matrix matrix{};                 // its rotation (CVector::FromMultiply3x3 0x59C6D0)
    std::int32_t moveState{};        // CPed::m_nMoveState (+0x534): 4 walk, 6 run, 7 sprint
    bool isPlayer{};
    bool inVehicle{};
    std::int32_t vehicle{-1};
};

// CTaskComplexGangFollower's fields the movement uses.
struct GangFollowerState {
    std::uint8_t slot{};             // +0x3C: the member slot, the formation's row
    bool followLeader{};             // +0x3D & 4: FUN_0065EE90(group's m_bMembersEnterLeadersVehicle)
    bool offsetFromSnapshot{};       // +0x3D & 0x10: the standing offset is kept for this snapshot
    bool leaderIsPlayer{};           // +0x3D & 8: never wanders off (the 1-in-2001 leave of +0x3D & 2)
    Vector3 leaderSnapshot{};        // +0x14: the leader's position the standing offset belongs to
    Vector3 offset{};                // +0x20
};

// CTaskComplexGangFollower::CTaskComplexGangFollower (0x65EAA0) as
// CPedGroupDefaultTaskAllocatorRandom::AllocateDefaultTasks (0x5F6E90) makes it for slot `slot`:
// the standing offset of that slot, the leader's position as the snapshot, flags 0x14 then
// & ~3, 8 for the player; then FUN_0065EE90 copies the group's follow flag into 4.
SA_CORE_API GangFollowerState MakeGangFollower(std::uint8_t slot, const GangLeaderView& leader, bool membersFollow);

// CTaskComplexGangFollower::CalculateOffsetPosition (0x65ED40): a moving leader rotates the
// moving row into its axes; a standing one keeps the standing row until it has gone more than
// 3 m (squared 9, 0x86F838) from the snapshot.
SA_CORE_API Vector3 CalculateOffsetPosition(GangFollowerState& state, const GangLeaderView& leader);

// CTaskComplexGangFollower's subtasks as far as the port runs them.
enum class GangFollowerTask : std::uint8_t {
    None,         // no leader: the task ends
    StandStill,   // CTaskSimpleStandStill(500, ..., 8.0)
    Pause,        // the 50 ms task 0x48E750 builds (vtable 0x85A278, type 202 TASK_SIMPLE_PAUSE)
    TurnToFaceMember, // CTaskComplexTurnToFaceEntityOrCoord at a random member (the leader for itself)
    SeekLeader,   // CTaskComplexSeekEntity(leader, 50000, 1000, 0.5, 5, 2) to leader + offset, sprint
    LeaveCar,     // CTaskComplexLeaveCar(own vehicle)
    CarDrive,     // CTaskSimpleCarDrive(own vehicle): sits in the leader's car
    Wander,       // left the group: CTaskComplexWanderGang
};

struct GangFollowerPed {
    bool inVehicle{};
    std::int32_t vehicle{-1};
    std::int32_t staticCounter{};    // CPedIntelligence +0x274 (m_AnotherStaticCounter)
};

// CTaskComplexGangFollower::CreateFirstSubTask (0x666160).
SA_CORE_API GangFollowerTask GangFollowerFirstTask(const GangFollowerState& state, bool hasLeader,
                                                   const GangLeaderView& leader, const GangFollowerPed& ped);
// CTaskComplexGangFollower::CreateNextSubTask (0x665E00) after `finished`. random30 is the
// CGeneral::GetRandomNumberInRange(0, 30) the executable draws after a stand-still (20 turns
// to a member). say is set to kFollowerArrived (probability 0.3) when the ped stops by a player.
SA_CORE_API GangFollowerTask GangFollowerNextTask(const GangFollowerState& state, bool hasLeader,
                                                  const GangLeaderView& leader, const GangFollowerPed& ped,
                                                  GangFollowerTask finished, std::int32_t random30,
                                                  std::int16_t& say);

// CTaskComplexGangFollower::ControlSubTask (0x662A10) while seeking: the go-to point (leader +
// offset, CTaskSimpleGoToPoint::UpdatePoint with radius 0.5 at 0x86FC78) and whether the
// follower stops instead (stuck more than 8 frames within 8 m of the leader, 64 at 0x86F82C).
struct GangFollowerSeek {
    Vector3 point{};
    bool standStill{};
    // CTaskComplexGoToPointAndStandStill::SelectMoveState (0x668250) with the seek's move-state
    // radius 5 (0x86F830) and the sprint radius 10: 4 walk, 6 run, 7 sprint.
    std::int32_t moveState{4};
};
SA_CORE_API GangFollowerSeek GangFollowerSeekStep(GangFollowerState& state, const GangLeaderView& leader,
                                                  const Vector3& pedPosition, const GangFollowerPed& ped);

// CGroupEventHandler::ComputeResponseLeaderEnteredCar (0x5F8900), the seats: the followers
// (mission peds first, then the others, each in slot order) up to the vehicle's
// m_nMaxPassengers get CTaskComplexEnterCarAsPassengerWait(car, the ped before them in that
// order or the leader, forceFrontSeat, PEDMOVE_RUN); the rest get the no-op task.
struct LeaderCarMember {
    std::int32_t ped{-1};
    bool createdByMission{};
};
struct LeaderCarInputs {
    std::array<LeaderCarMember, 7> followers{}; // membership slots 0..6
    std::int32_t leader{-1};
    std::uint8_t maxPassengers{};    // CVehicle +0x488
    std::int32_t vehicleSubClass{};  // +0x590: 9 (a bike) never forces the front seat
    std::int32_t vehicleType{};      // +0x594: 2 (a bike type) never forces it either
    std::int32_t frontPassenger{-1}; // +0x464 m_apPassengers[0]
    bool frontPassengerDontDrag{};   // its bDontDragMeOutCar
};
struct LeaderCarOrder {
    std::int32_t ped{-1};
    bool enter{};                    // EnterCarAsPassengerWait; false: the empty task
    std::int32_t waitFor{-1};        // the ped it lets in first
    bool forceFrontSeat{};           // ComputeTargetDoorToEnterAsPassenger(car, 0)
};
SA_CORE_API std::array<LeaderCarOrder, 7> ComputeResponseLeaderEnteredCar(const LeaderCarInputs& in);

// CEventLeaderEnteredCarAsDriver::AffectsPedGroup (0x4B0EF0): the group follows and a member
// is not in that car or is leaving it (task 704 TASK_COMPLEX_LEAVE_CAR).
SA_CORE_API bool LeaderEnteredCarAffectsGroup(bool membersEnterLeadersVehicle,
                                              std::span<const GangFollowerPed> members, std::int32_t vehicle,
                                              std::span<const bool> leaving);

// A ped FindPedToAttack looks at (the ped pool in slot order).
struct AttackCandidate {
    std::int32_t ped{-1};
    Vector3 position{};
    std::int32_t pedType{};
    bool isPlayer{};
    bool alive{true};
    bool member{};                   // in the player's group
};
// CPlayerPed::FindPedToAttack (0x60C5F0): the ped nearest the camera's line 100 m ahead of the
// player in 2D (CCollision::DistToLine), past 20 m from him by 0.2 a metre more, gang peds at
// half less 2 (not below 0). The pool is walked from the last slot down; -1 for none.
SA_CORE_API std::int32_t FindPedToAttack(const Vector3& playerCoors, float cameraFrontX, float cameraFrontY,
                                         std::span<const AttackCandidate> pool);

// CPlayerPed::PlayerWantsToAttack (0x60CC50), from CTaskSimplePlayerOnFoot::ProcessPlayerWeapon
// when the player attacks: with followers that follow, the target ped (or, without a target or
// with one that is no tag or targettable object, FindPedToAttack) is attacked. Returns the ped
// for PlayerGaveCommand_Attack, -1 for none.
struct WantsToAttackInputs {
    std::int32_t followers{};
    bool membersFollow{};            // CPedGroup +4
    std::int32_t target{-1};         // as GroupBehaviourInputs::target
    bool targetIsPed{};
    bool targetIsTagOrTargettableObject{};
};
SA_CORE_API std::int32_t PlayerWantsToAttack(const WantsToAttackInputs& in, std::int32_t foundPed);
// CPedGroup::PlayerGaveCommand_Attack (0x5F7CC0): the line once the group took the event (0 for a
// Grove target or none).
SA_CORE_API std::int16_t AttackOrderSpeech(std::int32_t targetPedType);

} // namespace sa
