#include "PedGroups.h"

namespace sa {

int PedGroups::AddGroup()
{
    for (int i = 0; i < kGroups; ++i)
    {
        Group& g = groups[i];
        if (!g.active)
        {
            g.active = true;
            for (int slot = 0; slot < kSlots; ++slot)
            {
                if (g.members[slot] != -1)
                {
                    RemoveMemberAt(i, slot);
                }
            }
            // CPedGroupIntelligence::Flush (0x5F7350): the tasks; the allocator type stays.
            g.missionGroup = false;
            return i;
        }
    }
    return -1;
}

void PedGroups::RemoveGroup(int group)
{
    if (group < 0 || group >= kGroups || !groups[group].active)
    {
        return;
    }
    groups[group].active = false;
    // CPedGroup::Flush (0x5FB790): CPedGroupMembership::Flush removes every member.
    for (int slot = 0; slot < kSlots; ++slot)
    {
        if (groups[group].members[slot] != -1)
        {
            RemoveMemberAt(group, slot);
        }
    }
}

void PedGroups::RemoveAllFollowers(int group)
{
    for (int slot = 0; slot < kLeader; ++slot)
    {
        if (groups[group].members[slot] != -1)
        {
            RemoveMemberAt(group, slot);
        }
    }
}

std::int32_t PedGroups::NewScriptHandle(int group)
{
    std::uint16_t& id = uniqueIds[group];
    id = id < 0xFFFE ? static_cast<std::uint16_t>(id + 1) : static_cast<std::uint16_t>(1);
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(id) << 16 | static_cast<std::uint32_t>(group));
}

std::int32_t PedGroups::ScriptHandle(int group) const
{
    if (group < 0 || group >= kGroups)
    {
        return -1;
    }
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(uniqueIds[group]) << 16 | static_cast<std::uint32_t>(group));
}

int PedGroups::IndexOfHandle(std::int32_t handle) const
{
    if (handle == -1)
    {
        return -1;
    }
    const std::uint32_t bits = static_cast<std::uint32_t>(handle);
    const std::uint32_t index = bits & 0xFFFF;
    if (index >= static_cast<std::uint32_t>(kGroups))
    {
        return -1; // the executable reads past its arrays here
    }
    return (bits >> 16) == uniqueIds[index] && groups[index].active ? static_cast<int>(index) : -1;
}

void PedGroups::SetLeader(int group, std::int32_t ped)
{
    Group& g = groups[group];
    if (ped != -1)
    {
        for (int slot = 0; slot < kSlots; ++slot)
        {
            if (g.members[slot] == ped)
            {
                RemoveMemberAt(group, slot);
                break;
            }
        }
    }
    if (g.members[kLeader] != -1)
    {
        RemoveMemberAt(group, kLeader);
    }
    g.members[kLeader] = ped;
    // CPedGroupMembership::AddMember: the decision maker of a non-player member is reset and an
    // unarmed leader may be given an object to hold; neither is ported.
}

void PedGroups::AddFollower(int group, std::int32_t ped)
{
    Group& g = groups[group];
    for (int slot = 0; slot < kLeader; ++slot)
    {
        if (g.members[slot] == ped)
        {
            return;
        }
    }
    if (g.members[kLeader] == ped)
    {
        return;
    }
    for (int slot = 0; slot < kLeader; ++slot)
    {
        if (g.members[slot] == -1)
        {
            g.members[slot] = ped;
            return;
        }
    }
}

void PedGroups::RemoveMemberAt(int group, int slot)
{
    // The radar blip cleared on death, the decision maker restored and bDrownsInWater are the
    // ped's own state and are not ported.
    groups[group].members[slot] = -1;
}

void PedGroups::RemoveMember(int group, std::int32_t ped)
{
    for (int slot = 0; slot < kSlots; ++slot)
    {
        if (groups[group].members[slot] == ped)
        {
            RemoveMemberAt(group, slot);
            return;
        }
    }
}

void PedGroups::RemoveNFollowers(int group, int count, const World& world)
{
    for (int slot = 0; slot < kLeader; ++slot)
    {
        const std::int32_t ped = groups[group].members[slot];
        if (ped != -1 && count > 0 && !(world.createdByMission && world.createdByMission(ped)))
        {
            RemoveMemberAt(group, slot);
            --count;
        }
    }
}

int PedGroups::CountMembersExcludingLeader(int group) const
{
    int count = 0;
    for (int slot = 0; slot < kLeader; ++slot)
    {
        count += groups[group].members[slot] != -1 ? 1 : 0;
    }
    return count;
}

bool PedGroups::IsMember(int group, std::int32_t ped) const
{
    if (ped == -1)
    {
        return false;
    }
    for (const std::int32_t member : groups[group].members)
    {
        if (member == ped)
        {
            return true;
        }
    }
    return false;
}

bool PedGroups::IsLeader(int group, std::int32_t ped) const
{
    return ped != -1 && groups[group].members[kLeader] == ped;
}

int PedGroups::GroupOf(std::int32_t ped) const
{
    if (ped == -1)
    {
        return -1;
    }
    for (int i = 0; i < kGroups; ++i)
    {
        if (groups[i].active && IsMember(i, ped))
        {
            return i;
        }
    }
    return -1;
}

void PedGroups::Forget(std::int32_t ped)
{
    for (Group& g : groups)
    {
        for (std::int32_t& member : g.members)
        {
            if (member == ped)
            {
                member = -1;
            }
        }
    }
}

} // namespace sa
