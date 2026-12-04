// The player's gang in the bootstrap game mode (sa PlayerGroup.h, docs/notes/player-group.ru.md):
// CPlayerPed::ProcessGroupBehaviour on the group keys, MakeThisPedJoinOurGroup for the ambient
// ped under the mouse aim, the follow / wait orders, each follower's CTaskComplexGangFollower,
// the seats in the player's car (CGroupEventHandler::ComputeResponseLeaderEnteredCar) and the
// attack order (PlayerWantsToAttack). The membership is the scripts' CPedGroups
// (ScriptMissionSystems): an ambient follower is the handle -2 - its population id. What is not
// ported is logged once and listed in the note.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaScriptWorld.h"
#include "SaVehicle.h"

#include "Cheat.h"
#include "PedList.h"
#include "PedDecision.h"
#include "ScriptWorldMission.h"
#include "TrafficOccupants.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaPlayerGroup, Log, All);

namespace
{

constexpr std::int32_t kMoveStill = 1, kMoveWalk = 4, kMoveRun = 6, kMoveSprint = 7;

void LogOnce(const TCHAR* What)
{
    static TSaPerRun<TSet<FString>> Logged;
    if (!Logged.Get().Contains(What))
    {
        Logged.Get().Add(What);
        UE_LOG(LogSaPlayerGroup, Warning, TEXT("Player group: not ported: %s"), What);
    }
}

// The seat's place in the car's frame, as SaScriptPeds.cpp and SaBootstrapTrafficOccupants.cpp
// draw their occupants.
FTransform FollowerSeatTransform(const ASaVehicle& Car, int32 Seat)
{
    const FSaVehicleModel& Model = Car.Model();
    const sa::Matrix Local = sa::PedPositionInCar(sa::Matrix{}, Model.FrontSeat, Model.BackSeat, Seat, Model.AnimGroup);
    const FMatrix U(FVector(Local.right.x, -Local.right.y, Local.right.z),
        FVector(-Local.forward.x, Local.forward.y, -Local.forward.z), FVector(Local.up.x, -Local.up.y, Local.up.z),
        FVector(Local.position.x * 100., -Local.position.y * 100., Local.position.z * 100.));
    return FTransform(U);
}

float Distance2D(const sa::Vector3& A, const sa::Vector3& B)
{
    const float Dx = A.x - B.x, Dy = A.y - B.y;
    return std::sqrt(Dx * Dx + Dy * Dy);
}

const TCHAR* TaskName(sa::GangFollowerTask Task)
{
    switch (Task)
    {
    case sa::GangFollowerTask::None: return TEXT("none");
    case sa::GangFollowerTask::StandStill: return TEXT("stand still");
    case sa::GangFollowerTask::Pause: return TEXT("pause");
    case sa::GangFollowerTask::TurnToFaceMember: return TEXT("turn to a member");
    case sa::GangFollowerTask::SeekLeader: return TEXT("seek the leader");
    case sa::GangFollowerTask::LeaveCar: return TEXT("leave the car");
    case sa::GangFollowerTask::CarDrive: return TEXT("sit in the car");
    case sa::GangFollowerTask::Wander: return TEXT("wander");
    }
    return TEXT("?");
}

} // namespace

void ASaBootstrapGameMode::ForgetPlayerGroupFollower(int32 PopulationId)
{
    FPlayerGroupFollower* Follower = PlayerGroupFollowers.Find(PopulationId);
    if (!Follower)
    {
        return;
    }
    if (Streamed)
    {
        if (TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(PopulationId); Found && *Found)
        {
            FStreamedState::FAmbientPed& Ambient = **Found;
            if (Ambient.InCarVehicle.Get() == Follower->Car.Get() && Follower->Seat != -1)
            {
                Ambient.InCarVehicle = nullptr;
            }
            if (Ambient.Physics)
            {
                Ambient.Physics->State.entityFlags |= sa::PedEntityFlag::kUsesCollision;
            }
        }
    }
    PlayerGroupFollowers.Remove(PopulationId);
    UE_LOG(LogSaPlayerGroup, Display, TEXT("Player group: ambient ped %d leaves the group."), PopulationId);
}

void ASaBootstrapGameMode::RecruitAmbientPed(int32 WorldId)
{
    sa::scm::ScriptMissionSystems* Missions = ScriptWorld ? ScriptWorld->MissionSystems() : nullptr;
    const int32* Population = Streamed ? Streamed->AmbientPedWorldIds.Find(WorldId) : nullptr;
    TUniquePtr<FStreamedState::FAmbientPed>* Found = Population ? Streamed->AmbientPeds.Find(*Population) : nullptr;
    if (!Missions || Missions->playerGroup < 0 || !Found || !*Found || !(*Found)->Physics)
    {
        return;
    }
    FAmbientPedPhysics& Physics = *(*Found)->Physics;
    sa::PedGroups& Groups = Missions->groups;
    const int Group = Missions->playerGroup;
    const std::int32_t Handle = AmbientGroupHandle(*Population);
    sa::JoinGroupInputs In;
    In.druggedUp = false; // CPed::bDruggedUp: no ambient ped is drugged in the port
    In.killingOnFoot = Physics.Intelligence.ActiveTaskType() == sa::ped_task::KillPedOnFoot;
    In.pedType = Physics.State.pedType;
    In.recruitCheat = CheatActive(sa::cheat::WannaBeInMyGang) || CheatActive(sa::cheat::NoOneCanStopUs) ||
                      CheatActive(sa::cheat::RocketMayhem);
    In.alreadyMember = Groups.IsMember(Group, Handle);
    In.maxFromRespect = PlayerStats.FindMaxNumberOfGroupMembers();
    In.scriptLimit = Missions->scriptLimitToGangSize;
    In.cityUnlocked = PlayerStats.GetStatValue(sa::kStatCityUnlocked);
    In.followers = Groups.CountMembersExcludingLeader(Group);
    const sa::JoinGroupResult Result = sa::MakeThisPedJoinOurGroup(In);
    UE_LOG(LogSaPlayerGroup, Display, TEXT("Player group: recruit ambient ped %d (type %d): outcome %d, limit %d, followers %d."),
        *Population, In.pedType, static_cast<int32>(Result.outcome), Result.limit, In.followers);
    switch (Result.outcome)
    {
    case sa::JoinGroupOutcome::None:
        return;
    case sa::JoinGroupOutcome::Drugged:
        if (Audio)
        {
            Audio->PlayerSay(sa::group_speech::kDrugsRefused);
        }
        return;
    case sa::JoinGroupOutcome::Refused:
        // CAEPedSpeechAudioEntity::SetCJMood(-1, 10000, 1, -1, -1) is not ported.
        if (Audio)
        {
            Audio->PlayerSay(sa::group_speech::kGangRecruit);
            Audio->PedSay(*Population, sa::group_speech::kGangJoinRefuse, 2500);
        }
        LogOnce(TEXT("CEventDontJoinPlayerGroup (the refusing ped's response)"));
        return;
    case sa::JoinGroupOutcome::Joined:
        break;
    }
    if (Audio)
    {
        Audio->PlayerSay(sa::group_speech::kGangRecruit);
    }
    // 0x60C9E0: out of its old group, CTaskComplexBeInGroup, AddFollower, CPedGroup::Process.
    if (const int Old = Groups.GroupOf(Handle); Old >= 0)
    {
        Groups.RemoveMember(Old, Handle);
    }
    Groups.AddFollower(Group, Handle);
    int Slot = -1;
    for (int I = 0; I < sa::PedGroups::kLeader; ++I)
    {
        if (Groups.groups[Group].members[I] == Handle)
        {
            Slot = I;
        }
    }
    if (Slot < 0)
    {
        return;
    }
    // CPed::GiveWeaponWhenJoiningGang: GiveDelayedWeapon's model wait is not ported, the weapon is
    // given at once.
    const sa::JoinWeapon Weapon = sa::GiveWeaponWhenJoiningGang(Physics.Weapons.Active().type == 0, false,
        CheatActive(sa::cheat::NoOneCanStopUs), CheatActive(sa::cheat::RocketMayhem));
    if (Weapon.type != 0 && WeaponsLoaded)
    {
        sa::WeaponOwner GiverInfo;
        GiverInfo.present = true;
        GiverInfo.pedType = Physics.State.pedType;
        Physics.Weapons.GiveWeapon(WeaponTable, Weapon.type, static_cast<std::uint32_t>(Weapon.ammo), GiverInfo, false);
        Physics.Weapons.SetCurrentWeapon(WeaponTable, Weapon.type);
        Physics.CombatProfile.activeWeapon = Weapon.type;
    }
    // bDrownsInWater = false, the stats and their message.
    Physics.State.pedFlags[1] &= ~0x100000u;
    IncrementPlayerStat(sa::kStatGangMembersRecruited, 1.f);
    PlayerStats.DisplayScriptStatUpdateMessage(true, 0x150, 1.f);
    LogOnce(TEXT("the friendly entity blip of a recruit (CRadar::SetEntityBlip, scale 2, cleared on death)"));
    LogOnce(TEXT("CEventNewGangMember to the group (its response, the members greeting the recruit)"));
    if (Audio)
    {
        Audio->PedSay(*Population, sa::group_speech::kGangJoinAccept, 2500);
    }
    sa::GangLeaderView Leader;
    Leader.position = PedPhysics.matrix.position;
    Leader.matrix = PedPhysics.matrix;
    Leader.moveState = PedPhysics.moveState;
    Leader.isPlayer = true;
    FPlayerGroupFollower Follower;
    Follower.Follow = sa::MakeGangFollower(static_cast<std::uint8_t>(Slot), Leader, bPlayerGroupMembersFollow);
    Follower.LastPosition = Physics.State.matrix.position;
    Follower.Task = sa::GangFollowerFirstTask(Follower.Follow, true, Leader, {});
    PlayerGroupFollowers.Add(*Population, Follower);
    UE_LOG(LogSaPlayerGroup, Display, TEXT("Player group: ambient ped %d joins in slot %d (weapon %d), %d followers."),
        *Population, Slot, Weapon.type, Groups.CountMembersExcludingLeader(Group));
}

// CPedGroupIntelligence::Process (0x5FC4A0): the event response allocator is deleted (0x69C2D0,
// its target and originator references cleaned) when the group no longer responds or the event
// is no longer valid. Here the group responds while a follower still has the attack, and the
// event is valid while the target the allocator names is in the world and alive
// (CEventPlayerCommandToGroup's source; IsCurrentEventValid).
void ASaBootstrapGameMode::StepPlayerGroupAttack()
{
    if (!Streamed || !Streamed->PlayerAttack)
    {
        return;
    }
    const std::uint32_t Target = Streamed->PlayerAttack->target();
    const int32 TargetId = Target != 0 ? FSaEntityReferences::PopulationIdOf(Target) : INDEX_NONE;
    const TUniquePtr<FStreamedState::FAmbientPed>* Found = Target != 0 ? Streamed->AmbientPeds.Find(TargetId) : nullptr;
    const bool Valid = Found && *Found && (*Found)->Physics && !(*Found)->Physics->bDead;
    bool Responding = false;
    for (const TPair<int32, FPlayerGroupFollower>& Pair : PlayerGroupFollowers)
    {
        Responding = Responding || (Target != 0 && Pair.Value.AttackTarget == TargetId);
    }
    if (Valid && Responding)
    {
        return;
    }
    for (TPair<int32, FPlayerGroupFollower>& Pair : PlayerGroupFollowers)
    {
        if (Pair.Value.AttackTarget == TargetId)
        {
            Pair.Value.AttackTarget = -1;
        }
    }
    Streamed->PlayerAttack.reset();
    UE_LOG(LogSaPlayerGroup, Display, TEXT("Player group: the attack on ambient ped %d ends (%s)."), TargetId,
        Valid ? TEXT("no follower attacks") : TEXT("the target is gone or dead"));
}

void ASaBootstrapGameMode::StepPlayerGroup()
{
    sa::scm::ScriptMissionSystems* Missions = ScriptWorld ? ScriptWorld->MissionSystems() : nullptr;
    if (!Missions || !Streamed)
    {
        return;
    }
    // CPedGroups::Process's membership (CWorld::Process 0x568AA1): dead members and followers
    // beyond the separation leave every group (SaBootstrapPedGroupMembership.cpp).
    ProcessPedGroupMembership();
    if (Missions->playerGroup < 0)
    {
        return;
    }
    sa::PedGroups& Groups = Missions->groups;
    const int Group = Missions->playerGroup;
    // CWorld::Remove's CEntity::ResolveReferences: the fields that name an ambient ped that left the
    // world (CPopulation, a car jack, the traffic, the scripts) become null.
    Streamed->EntityReferences.ForgetGoneAmbientPeds([this](int32 Id) {
        const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Id);
        return Found && *Found && (*Found)->Physics;
    });
    // Followers whose ped is gone, dead or no longer in the group (REMOVE_CHAR_FROM_GROUP).
    TArray<int32> Gone;
    for (const TPair<int32, FPlayerGroupFollower>& Pair : PlayerGroupFollowers)
    {
        const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Pair.Key);
        const bool Alive = Found && *Found && (*Found)->Physics && !(*Found)->Physics->bDead &&
                           !(*Found)->Physics->Intelligence.Dying();
        if (!Alive || !Groups.IsMember(Group, AmbientGroupHandle(Pair.Key)))
        {
            Gone.Add(Pair.Key);
        }
    }
    for (const int32 Id : Gone)
    {
        Groups.RemoveMember(Group, AmbientGroupHandle(Id));
        ForgetPlayerGroupFollower(Id);
    }
    StepPlayerGroupAttack();
    // CPed::CanBeDeleted: CPopulation keeps the followers.
    for (sa::PopulationPed& Ped : Streamed->PedPopulation.Peds())
    {
        Ped.playerGroupFollower = PlayerGroupFollowers.Contains(Ped.id);
    }

    // -SaPlayerGroupRecruit (checks): the nearest ambient ped in 10 m is the mouse target, as
    // if the player aimed at it, until it is in the group; then the aim is let go
    // (Clear3rdPersonMouseTarget), so the next taps are orders.
    const bool bTestRecruit = FParse::Param(SaCommandLine(), TEXT("SaPlayerGroupRecruit"));
    if (bTestRecruit && PlayerGroupFollowers.Num() > 0)
    {
        PedMouseTarget.ped = -1;
    }
    if (bTestRecruit && PedMouseTarget.ped == -1 && PlayerGroupFollowers.Num() == 0)
    {
        float Best = 10.f;
        for (const TPair<int32, int32>& Pair : Streamed->AmbientPedWorldIds)
        {
            const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Pair.Value);
            if (Found && *Found && (*Found)->Physics && !(*Found)->Physics->bDead)
            {
                const float D = Distance2D((*Found)->Physics->State.matrix.position, PedPhysics.matrix.position);
                if (D < Best)
                {
                    Best = D;
                    PedMouseTarget.ped = Pair.Key;
                    PedMouseTarget.keepUntil = Timer.State().timeInMilliseconds + 1000u;
                }
            }
        }
    }

    // -SaPlayerGroupAttackAt=<seconds> (checks only): once, at that game time and with followers,
    // the nearest living ambient ped outside the group within 30 m becomes the mouse target and
    // the fire button counts as just pressed, as if the player shot at it.
    bool bTestAttack = false;
    float AttackAt = 0.f;
    static TSaPerRun<bool> TestAttackDone;
    if (!TestAttackDone && PlayerGroupFollowers.Num() > 0 &&
        FParse::Value(SaCommandLine(), TEXT("SaPlayerGroupAttackAt="), AttackAt) &&
        Timer.State().timeInMilliseconds >= static_cast<uint32>(AttackAt * 1000.f))
    {
        float Best = 30.f;
        for (const TPair<int32, int32>& Pair : Streamed->AmbientPedWorldIds)
        {
            const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Pair.Value);
            if (Found && *Found && (*Found)->Physics && !(*Found)->Physics->bDead && !PlayerGroupFollowers.Contains(Pair.Value))
            {
                const float D = Distance2D((*Found)->Physics->State.matrix.position, PedPhysics.matrix.position);
                if (D < Best)
                {
                    Best = D;
                    PedMouseTarget.ped = Pair.Key;
                    PedMouseTarget.keepUntil = Timer.State().timeInMilliseconds + 1000u;
                    bTestAttack = true;
                }
            }
        }
        TestAttackDone = true;
        UE_LOG(LogSaPlayerGroup, Display, TEXT("Player group: -SaPlayerGroupAttackAt: %s."),
            bTestAttack ? TEXT("the fire button at the nearest ped outside the group") : TEXT("no ped outside the group within 30 m"));
    }

    // CPlayerPed::ProcessGroupBehaviour.
    sa::GroupBehaviourInputs In;
    In.inVehicle = PlayerInVehicle;
    In.forwardDown = PedPad.GetGroupControlForward();
    In.backDown = PedPad.GetGroupControlBack();
    // -SaPlayerGroupKey=<forward|back>@<seconds>[:<held seconds>][,...]: that key held at that game
    // time, 0.1 s by default (a tap), for checks without a window.
    FString Keys;
    if (FParse::Value(SaCommandLine(), TEXT("SaPlayerGroupKey="), Keys, false))
    {
        TArray<FString> Entries;
        Keys.ParseIntoArray(Entries, TEXT(","));
        const uint32 Now = Timer.State().timeInMilliseconds;
        for (const FString& Entry : Entries)
        {
            FString Name, When, At, Held;
            if (!Entry.Split(TEXT("@"), &Name, &When))
            {
                continue;
            }
            if (!When.Split(TEXT(":"), &At, &Held))
            {
                At = When;
                Held = TEXT("0.1");
            }
            const uint32 Ms = static_cast<uint32>(FCString::Atof(*At) * 1000.f);
            const uint32 For = static_cast<uint32>(FCString::Atof(*Held) * 1000.f);
            if (Now >= Ms && Now < Ms + For)
            {
                In.forwardDown = In.forwardDown || Name == TEXT("forward");
                In.backDown = In.backDown || Name == TEXT("back");
            }
        }
    }
    In.timeStep = Timer.State().timeStep;
    // CPed::m_pTargetedObject (the weapon lock-on, FindWeaponLockOnTarget 0x60DC50) is not
    // ported: the target is the mouse target, which TheCamera.m_bUseMouse3rdPerson allows.
    In.target = PedMouseTarget.ped;
    if (const int32* Population = In.target != -1 ? Streamed->AmbientPedWorldIds.Find(In.target) : nullptr)
    {
        const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(*Population);
        if (Found && *Found && (*Found)->Physics)
        {
            In.targetIsPed = true;
            In.targetPedType = (*Found)->Physics->State.pedType;
        }
    }
    In.recruitCheat = CheatActive(sa::cheat::WannaBeInMyGang) || CheatActive(sa::cheat::NoOneCanStopUs) ||
                      CheatActive(sa::cheat::RocketMayhem);
    In.frameCounter = StepFrameCounter();
    In.wantedLevel = PlayerWantedLevel();
    const sa::GroupBehaviourActions Actions = sa::ProcessGroupBehaviour(PlayerGroupControl, In);

    const auto Disband = [&] {
        const std::int32_t Followers = Groups.CountMembersExcludingLeader(Group);
        if (const std::int16_t Line = sa::DisbandSpeech(Followers); Line != 0 && Audio)
        {
            Audio->PlayerSay(Line);
        }
        // RemoveAllFollowers(true): the mission peds stay.
        for (int Slot = 0; Slot < sa::PedGroups::kLeader; ++Slot)
        {
            const std::int32_t Member = Groups.groups[Group].members[Slot];
            if (Member != -1 && !Missions->CreatedByMission(Member))
            {
                Groups.RemoveMemberAt(Group, Slot);
                ForgetPlayerGroupFollower(PopulationOfGroupHandle(Member));
            }
        }
        UE_LOG(LogSaPlayerGroup, Display, TEXT("Player group: disbanded (%d followers)."), Followers);
    };
    const auto Order = [&](bool Follow) {
        sa::FollowOrderInputs O;
        O.follow = Follow;
        O.say = true;
        O.followers = Groups.CountMembersExcludingLeader(Group);
        TArray<sa::Vector3> Positions;
        for (const TPair<int32, FPlayerGroupFollower>& Pair : PlayerGroupFollowers)
        {
            const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Pair.Key);
            if (Found && *Found && (*Found)->Physics)
            {
                Positions.Add((*Found)->Physics->State.matrix.position);
            }
        }
        O.furthestMember = sa::FindDistanceToFurthestMember(PedPhysics.matrix.position,
            std::span<const sa::Vector3>(Positions.GetData(), Positions.Num()));
        const sa::FollowOrderResult R = sa::TellGroupToStartFollowingPlayer(PlayerGroupControl, O);
        if (!R.applied)
        {
            return;
        }
        bPlayerGroupMembersFollow = Follow;
        // SetDefaultTaskAllocatorType(RANDOM): each member gets a new CTaskComplexGangFollower.
        sa::GangLeaderView Leader;
        Leader.position = PedPhysics.matrix.position;
        Leader.matrix = PedPhysics.matrix;
        Leader.moveState = PedPhysics.moveState;
        Leader.isPlayer = true;
        for (TPair<int32, FPlayerGroupFollower>& Pair : PlayerGroupFollowers)
        {
            Pair.Value.Follow = sa::MakeGangFollower(Pair.Value.Follow.slot, Leader, Follow);
            Pair.Value.Task = sa::GangFollowerFirstTask(Pair.Value.Follow, true, Leader, {});
            Pair.Value.bGather = R.gather;
            Pair.Value.AttackTarget = -1;
        }
        if (R.speech != 0 && Audio)
        {
            Audio->PlayerSay(R.speech);
        }
        UE_LOG(LogSaPlayerGroup, Display, TEXT("Player group: %s (%d followers, furthest %.1f m, line 0x%X)."),
            Follow ? TEXT("follow me") : TEXT("wait here"), O.followers, O.furthestMember, R.speech);
    };
    if (Actions.disbandOnForward)
    {
        Disband();
    }
    if (Actions.forwardOrder == 1)
    {
        Order(true);
    }
    if (Actions.forwardRecruit != -1)
    {
        RecruitAmbientPed(Actions.forwardRecruit);
    }
    if (Actions.disbandOnBack)
    {
        Disband();
    }
    if (Actions.backOrder == 0)
    {
        Order(false);
    }
    if (Actions.backRecruit != -1)
    {
        RecruitAmbientPed(Actions.backRecruit);
    }
    if (Actions.groveHateCops != -1)
    {
        LogOnce(TEXT("the Grove peds' hate of the cops while the player is wanted (CAcquaintance per ped)"));
    }

    // CTaskSimplePlayerOnFoot::ProcessPlayerWeapon (0x685A52): the fire button with a target
    // calls PlayerHasJustAttackedSomeone -> PlayerWantsToAttack.
    if (!PlayerInVehicle && PedMouseTarget.ped != -1 && (PedPad.WeaponJustDown(PlayerWeaponPed()) || bTestAttack))
    {
        sa::WantsToAttackInputs W;
        W.followers = Groups.CountMembersExcludingLeader(Group);
        W.membersFollow = bPlayerGroupMembersFollow;
        W.target = PedMouseTarget.ped;
        W.targetIsPed = In.targetIsPed;
        const std::int32_t Target = sa::PlayerWantsToAttack(W, -1);
        const int32* Population = Target != -1 ? Streamed->AmbientPedWorldIds.Find(Target) : nullptr;
        if (Population && !PlayerGroupFollowers.Contains(*Population))
        {
            // CPlayerPed::PlayerWantsToAttack's CEventPlayerCommandToGroupAttack -> the group's
            // CPedGroupIntelligence::Process: the earlier response allocator is deleted, then
            // CGroupEventHandler::ComputeResponsePlayerCommand (0x5FB470) makes
            // CTaskAllocatorPlayerCommandAttack (0x69C480) of the target, the target's own group
            // (CPedGroups::GetPedsGroup, -1 without one) and its ped type; the originator is
            // FindPlayerPed. The followers' targets below are the allocator's.
            Streamed->PlayerAttack.reset();
            Streamed->PlayerAttack = std::make_unique<sa::PlayerCommandAttackAllocator>(
                FSaEntityReferences::AmbientPed(*Population), Groups.GroupOf(AmbientGroupHandle(*Population)),
                In.targetPedType, FSaEntityReferences::kPlayer, Streamed->EntityReferences);
            const int32 AllocatorTarget = FSaEntityReferences::PopulationIdOf(Streamed->PlayerAttack->target());
            // CTaskAllocatorPlayerCommandAttack::ProcessGroup (0x69D110) -> CTaskAllocatorAttack::
            // ProcessGroup (0x69D0C0, its timer not set yet) -> CTaskAllocatorKillOnFoot::
            // AllocateTasks (0x69BCA0; the virtual AllocateTasks 0x69C4D0 runs only on a resync): the
            // members but the leader (CPedList::BuildListFromGroup_NoLeader 0x699DD0), without
            // those that do not listen to the player (RemovePedsThatDontListenToPlayer 0x69A420),
            // and, when the target's weapon is not melee, the armed ones moved to the cover list
            // (ExtractPedsWithGuns 0x69A4C0). PedList.h.
            const auto MemberPhysics = [this](std::int32_t Member) -> FAmbientPedPhysics* {
                const TUniquePtr<FStreamedState::FAmbientPed>* Found =
                    Streamed->AmbientPeds.Find(PopulationOfGroupHandle(Member));
                return Found && *Found ? (*Found)->Physics.Get() : nullptr;
            };
            sa::PedListServices ListServices;
            ListServices.inCarOrEntering = [](std::int32_t) { return false; }; // not asked here
            ListServices.killPedOnFootTarget = [](std::int32_t) { return sa::PedListAttackTarget{}; };
            // CPed::bDoesntListenToPlayerGroupCommands (+0x474 bit 5): the followers are ambient
            // peds, which never get the flag (only LISTEN_TO_PLAYER_GROUP_COMMANDS, 0x07CB, sets it).
            ListServices.doesntListen = [](std::int32_t) { return false; };
            ListServices.isMeleeWeapon = [&MemberPhysics](std::int32_t Member) {
                const FAmbientPedPhysics* P = MemberPhysics(Member);
                return !P || P->CombatProfile.weaponMelee;
            };
            sa::PedList NotUsingCover, UsingCover;
            NotUsingCover.BuildListFromGroup_NoLeader(Groups.groups[Group].members);
            NotUsingCover.RemovePedsThatDontListenToPlayer(ListServices); // the leader is the player
            const TUniquePtr<FStreamedState::FAmbientPed>* TargetPed = Streamed->AmbientPeds.Find(*Population);
            const bool TargetArmed = TargetPed && *TargetPed && (*TargetPed)->Physics &&
                                     !(*TargetPed)->Physics->CombatProfile.weaponMelee;
            if (TargetArmed)
            {
                UsingCover.ExtractPedsWithGuns(NotUsingCover, ListServices);
                if (UsingCover.count > 0)
                {
                    LogOnce(TEXT("CFormation::FindCoverPoints / DistributeDestinations_CoverPoints for the armed followers "
                                 "against an armed target: they attack without taking cover"));
                }
            }
            for (const sa::PedList* List : {&UsingCover, &NotUsingCover})
            {
                for (std::int32_t Index = 0; Index < List->count; ++Index)
                {
                    if (FPlayerGroupFollower* Follower = PlayerGroupFollowers.Find(PopulationOfGroupHandle(List->members[Index])))
                    {
                        Follower->AttackTarget = AllocatorTarget;
                    }
                }
            }
            if (const std::int16_t Line = sa::AttackOrderSpeech(In.targetPedType); Line != 0 && Audio)
            {
                Audio->PlayerSay(Line);
            }
            UE_LOG(LogSaPlayerGroup, Display,
                TEXT("Player group: attack ambient ped %d (CTaskAllocatorPlayerCommandAttack type %d, target group %d, ped type %d)."),
                AllocatorTarget, Streamed->PlayerAttack->GetType(), Streamed->PlayerAttack->groupId(),
                Streamed->PlayerAttack->pedType());
            LogOnce(TEXT("CTaskComplexKillPedOnFoot of the followers against a ped (the group attack): they run to the "
                         "target and the fight against a ped is not ported"));
        }
    }

    // The leader got in as the driver: CEventLeaderEnteredCarAsDriver.
    const bool Driving = PlayerInVehicle && Vehicle;
    if (Driving && !bPlayerGroupWasDriving)
    {
        TArray<sa::GangFollowerPed> Members;
        TArray<bool> Leaving;
        for (const TPair<int32, FPlayerGroupFollower>& Pair : PlayerGroupFollowers)
        {
            sa::GangFollowerPed M;
            M.inVehicle = Pair.Value.Seat != -1;
            M.vehicle = M.inVehicle && Pair.Value.Car.Get() == Vehicle ? 1 : 2;
            Members.Add(M);
            Leaving.Add(false);
        }
        if (sa::LeaderEnteredCarAffectsGroup(bPlayerGroupMembersFollow,
                std::span<const sa::GangFollowerPed>(Members.GetData(), Members.Num()), 1,
                std::span<const bool>(Leaving.GetData(), Leaving.Num())))
        {
            const FSaVehicleModel& Model = Vehicle->Model();
            int32 Doors = 0;
            for (const FSaVehicleFrame& Frame : Model.Frames)
            {
                Doors += Frame.Kind == ESaVehicleFrameKind::Door ? 1 : 0;
            }
            sa::LeaderCarInputs Car;
            Car.leader = -1;
            // CVehicleModelInfo's passenger count: the model id is not at hand here (0).
            Car.maxPassengers = static_cast<std::uint8_t>(sa::MaximumPassengers(0, 0, Doors,
                (Vehicle->Handling().modelFlags & 0x200) != 0, Model.BackSeat));
            Car.vehicleSubClass = Model.IsBike ? 9 : 0;
            for (int Slot = 0; Slot < sa::PedGroups::kLeader; ++Slot)
            {
                const std::int32_t Member = Groups.groups[Group].members[Slot];
                Car.followers[Slot] = {Member < -1 && PlayerGroupFollowers.Contains(PopulationOfGroupHandle(Member)) ? PopulationOfGroupHandle(Member) : -1, false};
            }
            const auto Orders = sa::ComputeResponseLeaderEnteredCar(Car);
            int32 NextSeat = 0;
            for (const sa::LeaderCarOrder& O : Orders)
            {
                FPlayerGroupFollower* F = O.ped != -1 ? PlayerGroupFollowers.Find(O.ped) : nullptr;
                if (!F)
                {
                    continue;
                }
                F->bBoarding = O.enter;
                F->WaitFor = O.waitFor;
                F->Seat = -1;
                F->Car = O.enter ? Vehicle : nullptr;
                // ComputeTargetDoorToEnterAsPassenger: the front seat when forced, else the next one.
                F->bLoggedTask = false;
                if (O.enter)
                {
                    F->TaskEndsMs = static_cast<uint32>(O.forceFrontSeat ? 0 : NextSeat++);
                }
                UE_LOG(LogSaPlayerGroup, Display, TEXT("Player group: ambient ped %d %s the player's car (after %d, front %d)."),
                    O.ped, O.enter ? TEXT("gets in") : TEXT("stays out of"), O.waitFor, O.forceFrontSeat ? 1 : 0);
            }
            LogOnce(TEXT("CTaskComplexEnterCarAsPassengerWait's door, opening and getting in: the follower is set in "
                         "its seat once it reaches the car (as the script peds)"));
        }
    }
    else if (!Driving && bPlayerGroupWasDriving)
    {
        // CEventLeaderExitedCarAsDriver -> ComputeResponseLeaderExitedCar: the passengers get out.
        for (TPair<int32, FPlayerGroupFollower>& Pair : PlayerGroupFollowers)
        {
            FPlayerGroupFollower& F = Pair.Value;
            F.bBoarding = false;
            if (F.Seat == -1)
            {
                continue;
            }
            TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(Pair.Key);
            if (Found && *Found && (*Found)->Physics)
            {
                FStreamedState::FAmbientPed& Ambient = **Found;
                sa::PedPhysicsState& State = Ambient.Physics->State;
                if (const ASaVehicle* Car = F.Car.Get())
                {
                    // The getting out is not ported: beside its door, 1.5 m to the car's side.
                    const sa::Matrix& M = Car->Physics().matrix;
                    const float Side = (F.Seat == 0 || F.Seat == 2) ? 1.5f : -1.5f;
                    State.matrix.position = {M.position.x + M.right.x * Side, M.position.y + M.right.y * Side,
                        M.position.z};
                }
                State.entityFlags |= sa::PedEntityFlag::kUsesCollision;
                Ambient.InCarVehicle = nullptr;
            }
            F.Seat = -1;
            F.Car = nullptr;
            F.Task = sa::GangFollowerTask::StandStill;
            F.TaskEndsMs = Timer.State().timeInMilliseconds + 500u;
            LogOnce(TEXT("CTaskComplexLeaveCar of the passengers (the door, the getting out, the 500 ms stagger)"));
        }
    }
    bPlayerGroupWasDriving = Driving;
}

bool ASaBootstrapGameMode::StepSeatedFollower(FAmbientPedPhysics& Physics, sa::PopulationPed& Ped)
{
    FPlayerGroupFollower* F = PlayerGroupFollowers.Find(Ped.id);
    const ASaVehicle* Car = F ? F->Car.Get() : nullptr;
    if (!F || F->Seat == -1 || !Car)
    {
        return false;
    }
    // CTaskSimpleCarDrive as a passenger: the ped rides at its seat (drawn there by InCarLocal).
    Physics.State.matrix.position = Car->Physics().matrix.position;
    Physics.State.moveSpeed = {};
    Ped.position = Physics.State.matrix.position;
    SnapshotAmbientPed(Ped);
    return true;
}

bool ASaBootstrapGameMode::StepPlayerGroupFollower(FAmbientPedPhysics& Physics, sa::PopulationPed& Ped, bool& bMoving)
{
    bMoving = false;
    FPlayerGroupFollower* F = PlayerGroupFollowers.Find(Ped.id);
    TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed ? Streamed->AmbientPeds.Find(Ped.id) : nullptr;
    if (!F || !Found || !*Found)
    {
        return false;
    }
    FStreamedState::FAmbientPed& Ambient = **Found;
    sa::PedPhysicsState& State = Physics.State;
    const uint32 Now = Timer.State().timeInMilliseconds;
    sa::GangLeaderView Leader;
    Leader.position = PedPhysics.matrix.position;
    Leader.matrix = PedPhysics.matrix;
    Leader.moveState = PedPhysics.moveState;
    Leader.isPlayer = true;
    Leader.inVehicle = PlayerInVehicle;
    Leader.vehicle = PlayerInVehicle && Vehicle ? 1 : -1;
    // CPedIntelligence +0x274: frames the ped has not moved while it means to.
    const float Moved = Distance2D(State.matrix.position, F->LastPosition);
    F->LastPosition = State.matrix.position;
    F->StaticCounter = F->MoveState >= kMoveWalk && Moved < 0.01f * Timer.State().timeStep ? F->StaticCounter + 1 : 0;
    sa::GangFollowerPed Me;
    Me.staticCounter = F->StaticCounter;

    sa::Vector3 Point{};
    int32 MoveState = kMoveStill;
    if (F->bBoarding && F->Car.IsValid())
    {
        // CTaskComplexEnterCarAsPassengerWait: the ped before it first, then to the car (run).
        const ASaVehicle* Car = F->Car.Get();
        const FPlayerGroupFollower* Before = F->WaitFor != -1 ? PlayerGroupFollowers.Find(F->WaitFor) : nullptr;
        if (Before && Before->bBoarding && Before->Seat == -1)
        {
            MoveState = kMoveStill; // CTaskSimpleWaitUntilPedIsInCar
        }
        else if (Distance2D(State.matrix.position, Car->Physics().matrix.position) <= 2.5f)
        {
            // Set in at the seat (see the log line in StepPlayerGroup).
            const int32 Seat = static_cast<int32>(F->TaskEndsMs);
            F->Seat = Seat;
            F->bBoarding = false;
            State.entityFlags &= ~sa::PedEntityFlag::kUsesCollision;
            Ambient.InCarVehicle = F->Car;
            Ambient.InCarLocal = FollowerSeatTransform(*Car, Seat);
            const sa::InCarAnimation Sit = sa::AddInCarAnimation(false, (Car->Handling().modelFlags & 4) != 0);
            if (!PedAnims.BlendAnimation(Ambient.Clump, Sit.group, Sit.id, 1000.f))
            {
                PedAnims.BlendAnimation(Ambient.Clump, 0, Sit.id, 1000.f);
            }
            F->MoveState = kMoveStill;
            UE_LOG(LogSaPlayerGroup, Display, TEXT("Player group: ambient ped %d sits in seat %d."), Ped.id, Seat);
            return true;
        }
        else
        {
            Point = Car->Physics().matrix.position;
            MoveState = kMoveRun;
        }
    }
    else if (F->AttackTarget != -1)
    {
        const TUniquePtr<FStreamedState::FAmbientPed>* Target = Streamed->AmbientPeds.Find(F->AttackTarget);
        if (!Target || !*Target || !(*Target)->Physics || (*Target)->Physics->bDead)
        {
            F->AttackTarget = -1;
        }
        else
        {
            Point = (*Target)->Physics->State.matrix.position;
            MoveState = Distance2D(State.matrix.position, Point) > 1.5f ? kMoveRun : kMoveStill;
        }
    }
    else if (F->bGather)
    {
        // CGroupEventHandler::ComputeResponseGather (0x5F99F0): CTaskComplexSeekEntity(player,
        // 50000, 1000, 7.5, 2, 2): within 7.5 m it is done; run beyond 2 m (radius 2, 0x668250).
        const float D = Distance2D(State.matrix.position, PedPhysics.matrix.position);
        if (D <= 7.5f)
        {
            F->bGather = false;
        }
        else
        {
            Point = PedPhysics.matrix.position;
            MoveState = kMoveRun;
        }
    }
    if (MoveState == kMoveStill && !F->bBoarding && F->AttackTarget == -1 && !F->bGather)
    {
        // CTaskComplexGangFollower.
        if (F->Task == sa::GangFollowerTask::SeekLeader)
        {
            const sa::GangFollowerSeek Seek = sa::GangFollowerSeekStep(F->Follow, Leader, State.matrix.position, Me);
            // The seek is achieved within 0.5 m of leader + offset (m_maxEntityDist2D 1 * 0.5).
            const bool Achieved = Distance2D(State.matrix.position, Seek.point) <= 0.5f;
            if (Seek.standStill)
            {
                F->Task = sa::GangFollowerTask::StandStill;
                F->TaskEndsMs = Now + 500u;
            }
            else if (Achieved)
            {
                std::int16_t Say = 0;
                F->Task = sa::GangFollowerNextTask(F->Follow, true, Leader, Me, sa::GangFollowerTask::SeekLeader,
                    static_cast<std::int32_t>(Random.Next() % 31), Say);
                F->TaskEndsMs = Now + (F->Task == sa::GangFollowerTask::Pause ? 50u : 500u);
                if (Say != 0)
                {
                    AmbientPedSay(Ped.id, Say, 0.3f);
                }
            }
            else
            {
                Point = Seek.point;
                MoveState = Seek.moveState;
            }
        }
        else if (Now >= F->TaskEndsMs)
        {
            std::int16_t Say = 0;
            const sa::GangFollowerTask Finished = F->Task;
            F->Task = sa::GangFollowerNextTask(F->Follow, true, Leader, Me, Finished,
                static_cast<std::int32_t>(Random.Next() % 31), Say);
            F->TaskEndsMs = Now + (F->Task == sa::GangFollowerTask::Pause ? 50u : 500u);
            if (Say != 0)
            {
                AmbientPedSay(Ped.id, Say, 0.3f);
            }
            if (F->Task == sa::GangFollowerTask::TurnToFaceMember || F->Task == sa::GangFollowerTask::LeaveCar ||
                F->Task == sa::GangFollowerTask::CarDrive)
            {
                LogOnce(TEXT("the gang follower's turn to a member, hand signals, held objects and the gangs block anims"));
            }
        }
    }
    if (!F->bLoggedTask)
    {
        F->bLoggedTask = true;
        UE_LOG(LogSaPlayerGroup, Display, TEXT("Player group: ambient ped %d: %s."), Ped.id, TaskName(F->Task));
    }
    // CTaskSimpleGoToPoint: the heading towards the point at the stats' rate, the move clip.
    if (MoveState >= kMoveWalk)
    {
        const float Dx = Point.x - State.matrix.position.x, Dy = Point.y - State.matrix.position.y;
        State.aimingRotation = std::atan2(-Dx, Dy);
        // CPed::CalculateNewVelocity's turn with its ramping factor (sa::CalculateNewHeading, bug 320).
        TurnAmbientPedHeading(Physics, Physics.Context->headingRateMultiplier);
        bMoving = true;
    }
    State.moveState = MoveState;
    if (MoveState != F->MoveState)
    {
        F->MoveState = MoveState;
        const int32 AnimGroup = Streamed->PedModelAnimGroups.FindRef(Ped.model);
        const std::int32_t Anim = MoveState == kMoveSprint ? sa::move_anim::Sprint
            : MoveState == kMoveRun ? sa::move_anim::Run
            : MoveState == kMoveWalk ? sa::move_anim::Walk : sa::move_anim::Idle;
        if (!PedAnims.BlendAnimation(Ambient.Clump, AnimGroup, Anim, 4.f))
        {
            PedAnims.BlendAnimation(Ambient.Clump, sa::move_anim::GroupDefault, Anim, 4.f);
        }
    }
    return true;
}
