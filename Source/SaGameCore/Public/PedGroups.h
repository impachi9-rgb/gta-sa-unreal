#pragma once

#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>

// CPedGroups and CPedGroupMembership of gta_sa.exe 1.0 US (docs/notes/ped-groups.ru.md): eight
// groups of a leader and up to seven followers. The executable keeps CPed pointers; the port keeps
// script ped handles (-1 for an empty slot). The group intelligence (default task allocators, the
// follow, formation and attack tasks) is not ported: only the allocator type is kept.
namespace sa {

class SA_CORE_API PedGroups {
public:
    static constexpr int kGroups = 8;  // CPedGroups::ms_groups (0xC09920, 0x2D4 bytes each)
    static constexpr int kSlots = 8;   // CPedGroupMembership::m_apMembers
    static constexpr int kLeader = 7;  // the leader's slot

    struct Group {
        bool active{};                      // CPedGroups::ms_activeGroups (0xC098E0)
        bool missionGroup{};                // CPedGroup::m_bIsMissionGroup (+0x2D0)
        bool membersEnterLeadersVehicle{true}; // CPedGroup +0x04 (SET_GROUP_FOLLOW_STATUS)
        std::int32_t defaultTaskAllocatorType{-1}; // SetDefaultTaskAllocatorType's argument
        std::array<std::int32_t, kSlots> members{-1, -1, -1, -1, -1, -1, -1, -1};
    };

    // What the membership asks about a ped.
    struct World {
        std::function<bool(std::int32_t ped)> isPlayer;         // CPed::IsPlayer
        std::function<bool(std::int32_t ped)> createdByMission; // m_nCreatedBy == PED_MISSION (2)
    };

    std::array<Group, kGroups> groups{};
    std::array<std::uint16_t, kGroups> uniqueIds{}; // CTheScripts' type-8 ids (0xC098D0)

    int AddGroup();                 // CPedGroups::AddGroup (0x5FB800): -1 when all are active
    void RemoveGroup(int group);    // CPedGroups::RemoveGroup (0x5FB870): inactive and flushed
    void RemoveAllFollowers(int group); // CPedGroups::RemoveAllFollowersFromGroup (0x5FB8A0)

    // CTheScripts::GetNewUniqueScriptThingIndex (0x483720) for type 8: the next id (1..0xFFFE),
    // the handle (id << 16) | index.
    std::int32_t NewScriptHandle(int group);
    // The handle of a group without a new id (GET_PLAYER_GROUP, 0x4810C0).
    std::int32_t ScriptHandle(int group) const;
    // CTheScripts::GetActualScriptThingIndex (0x4839A0) for type 8: -1 unless the id matches
    // and the group is active.
    int IndexOfHandle(std::int32_t handle) const;

    // CPedGroupMembership (one group's members).
    void SetLeader(int group, std::int32_t ped);                     // 0x5FB9C0
    void AddFollower(int group, std::int32_t ped);                   // 0x5F8020
    void RemoveMemberAt(int group, int slot);                        // 0x5F80D0
    void RemoveMember(int group, std::int32_t ped);                  // 0x5FB210
    void RemoveNFollowers(int group, int count, const World& world); // 0x5FB1D0
    int CountMembersExcludingLeader(int group) const;                // 0x5F6AA0
    std::int32_t Leader(int group) const { return groups[group].members[kLeader]; }
    bool IsMember(int group, std::int32_t ped) const;                // 0x5F6A10
    bool IsLeader(int group, std::int32_t ped) const;                // 0x5F69C0
    // CPedGroups::GetPedsGroup (0x5F7E80): the first active group the ped is in, -1 for none.
    int GroupOf(std::int32_t ped) const;
    // A ped that left the world: every slot naming it is emptied (CEntity::CleanUpOldReference).
    void Forget(std::int32_t ped);
};

} // namespace sa
