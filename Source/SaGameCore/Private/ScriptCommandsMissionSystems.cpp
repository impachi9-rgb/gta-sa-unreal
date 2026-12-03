// The commands of ped groups, the wanted level and PRINT: parameters in the order of gta_sa.exe
// 1.0 US, the work in ScriptMissionSystems (CPedGroups) and ScriptText. Registered after the other
// families: it takes over the group commands they forwarded to ScriptPeds and ScriptPlayers.
// docs/notes/ped-groups.ru.md.
#include "ScriptCommandHelpers.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace sa::scm {
namespace {

using namespace commands;
#define CMD SCM_COMMAND

ScriptMissionSystems& Missions(ScriptVm& vm) { return *vm.world.missions; }

PedGroups::World GroupWorld(ScriptVm& vm)
{
    PedGroups::World w;
    w.isPlayer = [&vm](std::int32_t ped) { return ped != -1 && ped == vm.world.players->GetPlayerChar(0); };
    w.createdByMission = [&vm](std::int32_t ped) { return vm.world.missions->CreatedByMission(ped); };
    return w;
}

// CPedPool::GetAtRef: the handle, or -1 for none.
std::int32_t PedAt(ScriptVm& vm, std::int32_t handle)
{
    if (handle == vm.world.players->GetPlayerChar(0))
    {
        return handle;
    }
    return vm.world.peds->Exists(handle) ? handle : -1;
}

// 0x00BB PRINT key ms flag (T C2, 0x4680CF): CMessages::AddMessage, queued behind the current one.
CMD(Print) {
    const std::string key = Label(vm, s);
    vm.CollectParameters(s, 2);
    // 0x468119: the brief history flag goes with the message and is set again (0x46813F).
    vm.world.text->Print(key, I(vm, 0), I(vm, 1), false, vm.addNextMessageToPreviousBriefs);
    vm.addNextMessageToPreviousBriefs = true;
    return R::Continue;
}

// 0x010D ALTER_WANTED_LEVEL player level, 0x010E ALTER_WANTED_LEVEL_NO_DROP (C2, 0x4699BB, 0x4699E8).
CMD(AlterWantedLevel) {
    vm.CollectParameters(s, 2);
    if (command == 0x010D)
    {
        Missions(vm).SetWantedLevel(I(vm, 0), I(vm, 1));
    }
    else
    {
        Missions(vm).SetWantedLevelNoDrop(I(vm, 0), I(vm, 1));
    }
    return R::Continue;
}

// 0x0110 CLEAR_WANTED_LEVEL player (C1, 0x469A52): CPlayerPed::SetWantedLevel(0).
CMD(ClearWantedLevel) {
    vm.CollectParameters(s, 1);
    Missions(vm).SetWantedLevel(I(vm, 0), 0);
    return R::Continue;
}

// 0x03C7 SET_WANTED_MULTIPLIER multiplier (C1, 0x485003): the raw value into m_fMultiplier.
CMD(SetWantedMultiplier) {
    vm.CollectParameters(s, 1);
    Missions(vm).SetWantedMultiplier(F(vm, 0));
    return R::Continue;
}

// 0x050F GET_MAX_WANTED_LEVEL var (S1, 0x48CB51).
CMD(GetMaxWantedLevel) {
    Store(vm, s, {Missions(vm).GetMaxWantedLevel()});
    return R::Continue;
}

// 0x062F CREATE_GROUP allocator var (C1 P S1, 0x492258): CPedGroups::AddGroup, the default task
// allocator type, a mission group, a new type-8 handle; a mission script adds it to the cleanup
// list (type 5). The handle already in the variable (peeked) is not used for anything else.
// AddGroup's -1 (all eight groups active) indexes before the array in the executable; here no
// group is touched and the handle stored is -1's.
CMD(CreateGroup) {
    vm.CollectParameters(s, 1);
    const std::int32_t allocator = I(vm, 0);
    PedGroups& groups = Missions(vm).groups;
    const int index = groups.AddGroup();
    std::int32_t handle = -1;
    if (index >= 0)
    {
        groups.groups[index].defaultTaskAllocatorType = allocator;
        groups.groups[index].missionGroup = true;
        handle = groups.NewScriptHandle(index);
    }
    else
    {
        Missions(vm).Unimplemented("Groups", "CREATE_GROUP with all eight groups active");
    }
    Store(vm, s, {handle});
    return R::Continue;
}

// 0x0630 SET_GROUP_LEADER group ped (C2, 0x4922D8): a ped that is not a player gets
// CTaskComplexBeInGroup(group, leader); the membership's leader becomes the ped.
CMD(SetGroupLeader) {
    vm.CollectParameters(s, 2);
    PedGroups& groups = Missions(vm).groups;
    const int index = groups.IndexOfHandle(I(vm, 0));
    const std::int32_t ped = PedAt(vm, I(vm, 1));
    if (index >= 0 && index < PedGroups::kGroups)
    {
        groups.SetLeader(index, ped);
    }
    return R::Continue;
}

// 0x0631 SET_GROUP_MEMBER group ped (C2, 0x4923BA): the ped gets CTaskComplexBeInGroup(group); a
// full group (seven followers) led by a player first drops one; the ped follows. When the leader
// is in or entering a car, a group event sends the followers to it (not ported).
CMD(SetGroupMember) {
    vm.CollectParameters(s, 2);
    PedGroups& groups = Missions(vm).groups;
    const int index = groups.IndexOfHandle(I(vm, 0));
    const std::int32_t ped = PedAt(vm, I(vm, 1));
    if (index < 0 || index >= PedGroups::kGroups)
    {
        return R::Continue;
    }
    const PedGroups::World world = GroupWorld(vm);
    const std::int32_t leader = groups.Leader(index);
    if (groups.CountMembersExcludingLeader(index) >= 7 && leader != -1 && world.isPlayer(leader))
    {
        groups.RemoveNFollowers(index, 1, world);
    }
    groups.AddFollower(index, ped);
    return R::Continue;
}

// 0x0632 REMOVE_GROUP group (C1, 0x4926E9): a group led by a player only loses its followers.
CMD(RemoveGroup) {
    vm.CollectParameters(s, 1);
    PedGroups& groups = Missions(vm).groups;
    const int index = groups.IndexOfHandle(I(vm, 0));
    if (index >= 0 && index < PedGroups::kGroups)
    {
        const std::int32_t leader = groups.groups[index].active ? groups.Leader(index) : -1;
        if (leader != -1 && GroupWorld(vm).isPlayer(leader))
        {
            groups.RemoveAllFollowers(index);
        }
        else
        {
            groups.RemoveGroup(index);
        }
    }
    return R::Continue;
}

// 0x06C9 REMOVE_CHAR_FROM_GROUP ped (C1, 0x497CFB): a member that is not its group's leader leaves.
CMD(RemoveCharFromGroup) {
    vm.CollectParameters(s, 1);
    PedGroups& groups = Missions(vm).groups;
    const std::int32_t ped = PedAt(vm, I(vm, 0));
    const int index = groups.GroupOf(ped);
    if (index >= 0 && !groups.IsLeader(index, ped))
    {
        groups.RemoveMember(index, ped);
    }
    return R::Continue;
}

// 0x06EE IS_GROUP_MEMBER ped group (C2, 0x49873B).
CMD(IsGroupMember) {
    vm.CollectParameters(s, 2);
    PedGroups& groups = Missions(vm).groups;
    const std::int32_t ped = PedAt(vm, I(vm, 0));
    const int index = groups.IndexOfHandle(I(vm, 1));
    vm.UpdateCompareFlag(s, index >= 0 && index < PedGroups::kGroups && groups.IsMember(index, ped));
    return R::Continue;
}

// 0x07AF GET_PLAYER_GROUP player var (C1 S1, 0x46C334): the handle of m_nPlayerGroup.
CMD(GetPlayerGroup) {
    vm.CollectParameters(s, 1);
    Store(vm, s, {Missions(vm).groups.ScriptHandle(Missions(vm).playerGroup)});
    return R::Continue;
}

// 0x08F4 SET_SCRIPT_LIMIT_TO_GANG_SIZE size (C1): the player data's byte +0x43.
CMD(SetScriptLimitToGangSize) {
    vm.CollectParameters(s, 1);
    vm.world.game->SetScriptLimitToGangSize(static_cast<std::uint8_t>(I(vm, 0)));
    Missions(vm).scriptLimitToGangSize = static_cast<std::uint8_t>(I(vm, 0));
    return R::Continue;
}

// 0x087F SET_CHAR_NEVER_LEAVES_GROUP ped flag (C2; gtasa-pc-matching script11.cpp, CRunningScript::ProcessCommands2100To2199): the
// ped's bNeverLeavesGroup. The exe writes the flag through CPedPool::GetAt without a check; the
// port keeps it by handle.
CMD(SetCharNeverLeavesGroup) {
    vm.CollectParameters(s, 2);
    std::vector<std::int32_t>& flagged = Missions(vm).neverLeavesGroup;
    const std::int32_t ped = I(vm, 0);
    flagged.erase(std::remove(flagged.begin(), flagged.end(), ped), flagged.end());
    if (I(vm, 1) != 0)
    {
        flagged.push_back(ped);
    }
    return R::Continue;
}

// 0x09DD MAKE_ROOM_IN_PLAYER_GANG_FOR_MISSION_PEDS count (C1, 0x47AD5A): followers - script
// limit - count, when positive, are dropped (RemoveNFollowers keeps mission peds).
CMD(MakeRoomInPlayerGang) {
    vm.CollectParameters(s, 1);
    ScriptMissionSystems& m = Missions(vm);
    if (m.playerGroup < 0)
    {
        return R::Continue;
    }
    const int excess = m.groups.CountMembersExcludingLeader(m.playerGroup) - static_cast<int>(m.scriptLimitToGangSize) - I(vm, 0);
    if (excess > 0)
    {
        m.groups.RemoveNFollowers(m.playerGroup, excess, GroupWorld(vm));
    }
    return R::Continue;
}

#undef CMD

} // namespace


void RegisterMissionSystemCommands()
{
    const std::pair<int, CommandHandler> table[] = {
        {0x00BB, Print}, {0x010D, AlterWantedLevel}, {0x010E, AlterWantedLevel}, {0x0110, ClearWantedLevel},
        {0x03C7, SetWantedMultiplier}, {0x050F, GetMaxWantedLevel}, {0x062F, CreateGroup}, {0x0630, SetGroupLeader},
        {0x0631, SetGroupMember}, {0x0632, RemoveGroup}, {0x06C9, RemoveCharFromGroup}, {0x06EE, IsGroupMember},
        {0x07AF, GetPlayerGroup}, {0x087F, SetCharNeverLeavesGroup}, {0x08F4, SetScriptLimitToGangSize}, {0x09DD, MakeRoomInPlayerGang},
    };
    for (const auto& [command, handler] : table)
    {
        ScriptVm::Register(command, handler);
    }
}

// The neutral defaults: no wanted level, no mission peds.
void ScriptMissionSystems::SetUpPlayerGroup(std::int32_t playerPed)
{
    if (playerGroup < 0)
    {
        playerGroup = groups.AddGroup();
    }
    if (playerGroup >= 0)
    {
        groups.SetLeader(playerGroup, playerPed);
    }
}
void ScriptMissionSystems::SetWantedLevel(int, std::int32_t) { Unimplemented("Wanted", "SetWantedLevel"); }
void ScriptMissionSystems::SetWantedLevelNoDrop(int, std::int32_t) { Unimplemented("Wanted", "SetWantedLevelNoDrop"); }
void ScriptMissionSystems::SetWantedMultiplier(float) { Unimplemented("Wanted", "SetWantedMultiplier"); }
std::int32_t ScriptMissionSystems::GetMaxWantedLevel()
{
    Unimplemented("Wanted", "GetMaxWantedLevel");
    return 6;
}
bool ScriptMissionSystems::CreatedByMission(std::int32_t) { return true; }

} // namespace sa::scm
