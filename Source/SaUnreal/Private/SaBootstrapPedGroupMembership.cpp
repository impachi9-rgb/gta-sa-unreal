// The membership half of CPedGroups::Process (0x5FC800) over the core's PedGroups
// (PedGroupMembership.cpp, proven by tests/ped_group_membership_comparison.cpp): CWorld::Process
// (0x568AA1) runs CPedGroup::Process (0x5FC7E0) for every active group, whose
// CPedGroupMembership::Process (0x5FBA60) drops dead members, appoints a new leader and drops the
// followers farther from the leader than the group's separation (60 m); an emptied group is
// removed. docs/notes/core-host-usage.ru.md, docs/notes/ped-groups.ru.md.
//
// -SaNoPedGroupMembership leaves the membership as the scripts and the player's orders set it
// (the port before this file). What is not ported is logged once.
#include "SaBootstrapGameMode.h"
#include "SaScenarioSequence.h"
#include "SaScriptEntities.h"
#include "SaScriptWorld.h"
#include "SaVehicle.h"

#include "PedGroups.h"
#include "ScriptWorldMission.h"

#include <cmath>

DEFINE_LOG_CATEGORY_STATIC(LogSaPedGroupMembership, Log, All);

namespace
{
void LogNotPortedOnce(const TCHAR* What)
{
    static TSaPerRun<TSet<FString>> Logged;
    if (!Logged.Get().Contains(What))
    {
        Logged.Get().Add(What);
        UE_LOG(LogSaPedGroupMembership, Display, TEXT("Ped groups: not ported: %s"), What);
    }
}
}

bool FSaScriptWorld::ScriptPedGroupView(std::int32_t Handle, sa::Vector3& Position, bool& bAlive) const
{
    const FScriptEntities::FPed* Ped = Entities ? Entities->Peds.Find(Handle) : nullptr;
    if (!Ped)
    {
        return false;
    }
    Position = Ped->Position;
    bAlive = Ped->Alive;
    return true;
}

void ASaBootstrapGameMode::ProcessPedGroupMembership()
{
    sa::scm::ScriptMissionSystems* Missions = ScriptWorld ? ScriptWorld->MissionSystems() : nullptr;
    if (!Missions || !Streamed || SaRunParam(TEXT("SaNoPedGroupMembership")))
    {
        return;
    }
    LogNotPortedOnce(TEXT("CPedGroupIntelligence::Process (the group's default task allocators), the random gangs' "
                          "decision makers while the player is on a mission, and the ped side of a removal "
                          "(radar blip, decision maker, drowning flag) for script peds"));
    LogNotPortedOnce(TEXT("CPed::m_nAreaCode: every ped is taken to be in CGame::currArea"));
    const sa::Vector3 PlayerPosition = Vehicle && PlayerInVehicle ? Vehicle->Physics().matrix.position : PedPhysics.matrix.position;

    // What the membership reads of a ped handle: the player (1), a script ped (>= 0) or an
    // ambient follower (below -1, AmbientGroupHandle).
    struct FView
    {
        bool bKnown{};
        bool bAlive{};
        sa::Vector3 Position{};
    };
    const auto View = [this, &PlayerPosition](std::int32_t Ped) -> FView
    {
        FView Out;
        if (Ped == FSaScriptWorld::kPlayerPed)
        {
            // The player leads his group; ProcessMembership never removes him as its leader.
            Out = {true, true, PlayerPosition};
        }
        else if (Ped >= 0)
        {
            Out.bKnown = ScriptWorld->ScriptPedGroupView(Ped, Out.Position, Out.bAlive);
        }
        else if (Ped < -1)
        {
            const TUniquePtr<FStreamedState::FAmbientPed>* Found = Streamed->AmbientPeds.Find(PopulationOfGroupHandle(Ped));
            if (Found && *Found && (*Found)->Physics)
            {
                const FAmbientPedPhysics& Physics = *(*Found)->Physics;
                Out = {true, !Physics.bDead && !Physics.Intelligence.Dying(), Physics.State.matrix.position};
            }
        }
        // A handle that names no ped any more: CEntity::CleanUpOldReference would have cleared the
        // slot; here it reads as a dead member, which the membership drops.
        return Out;
    };

    sa::PedGroups& Groups = Missions->groups;
    sa::PedGroups::MembershipServices Services;
    Services.isPlayer = [](std::int32_t Ped) { return Ped == FSaScriptWorld::kPlayerPed; };
    Services.isAlive = [&View](std::int32_t Ped) { const FView V = View(Ped); return V.bKnown && V.bAlive; };
    // CPed::bNeverLeavesGroup: SET_CHAR_NEVER_LEAVES_GROUP (0x087F) for script peds. The player's
    // own temporary setting of it while he drives (CPlayerPed::ProcessGroupBehaviour, 0xC0BC08)
    // is not ported.
    Services.neverLeavesGroup = [Missions](std::int32_t Ped) { return Missions->NeverLeavesGroup(Ped); };
    Services.position = [&View](std::int32_t Ped) { return View(Ped).Position; };
    Services.area = [this](std::int32_t) { return static_cast<std::uint8_t>(CurrArea); };
    Services.registerReference = [](int, int, std::int32_t) {};
    Services.setDecisionMaker = [](std::int32_t, std::int32_t) {};
    Services.removeMember = [this, &View, &Groups](int Group, int Slot, std::int32_t Ped)
    {
        const FView V = View(Ped);
        const FView Leader = View(Groups.Leader(Group));
        const float Dx = V.Position.x - Leader.Position.x, Dy = V.Position.y - Leader.Position.y,
                    Dz = V.Position.z - Leader.Position.z;
        UE_LOG(LogSaPedGroupMembership, Display,
            TEXT("Ped groups: group %d slot %d: ped %d leaves (%s, %.1f m from the leader)."), Group, Slot, Ped,
            !V.bKnown ? TEXT("gone") : !V.bAlive ? TEXT("dead") : TEXT("too far"),
            Leader.bKnown ? std::sqrt(Dx * Dx + Dy * Dy + Dz * Dz) : -1.f);
        if (Ped < -1)
        {
            ForgetPlayerGroupFollower(PopulationOfGroupHandle(Ped));
        }
    };

    for (int Group = 0; Group < sa::PedGroups::kGroups; ++Group)
    {
        if (!Groups.groups[Group].active)
        {
            continue;
        }
        Groups.ProcessMembership(Group, Services);
        // 0x5FC82D: a group without members is removed.
        if (Groups.CountMembers(Group) == 0)
        {
            Groups.RemoveGroup(Group);
            if (Group == Missions->playerGroup)
            {
                // The player leads his group, so this needs a player ped that is not one.
                UE_LOG(LogSaPedGroupMembership, Warning, TEXT("Ped groups: the player's group %d emptied and was removed."), Group);
            }
            else
            {
                UE_LOG(LogSaPedGroupMembership, Display, TEXT("Ped groups: group %d has no members and is removed."), Group);
            }
        }
    }
}
