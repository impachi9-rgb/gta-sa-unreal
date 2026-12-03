#pragma once

#include "SaCoreExport.h"
#include "Collision.h"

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
        std::int32_t membershipOwner{-1}; // Explicit group handle, not a native CPedGroup pointer.
        float maxSeparation{60.0f};
    };

    // What the membership asks about a ped.
    struct World {
        std::function<bool(std::int32_t ped)> isPlayer;         // CPed::IsPlayer
        std::function<bool(std::int32_t ped)> createdByMission; // m_nCreatedBy == PED_MISSION (2)
    };

    // Required services for the membership operations below. Removal performs the ped-side
    // cleanup of 0x5F80D0 (references, radar, decision maker, drowning); the core clears the slot
    // afterwards. Callbacks must not mutate membership. No missing-service fallback is used.
    struct MembershipServices {
        std::function<bool(std::int32_t)> isPlayer;
        std::function<bool(std::int32_t)> isAlive;
        std::function<bool(std::int32_t)> neverLeavesGroup;
        std::function<Vector3(std::int32_t)> position;
        std::function<std::uint8_t(std::int32_t)> area;
        std::function<void(int group, int slot, std::int32_t ped)> registerReference;
        std::function<void(std::int32_t ped, std::int32_t type)> setDecisionMaker;
        std::function<void(int group, int slot, std::int32_t ped)> removeMember;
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
    std::int32_t Leader(int group) const { return groups[group].members[kLeader]; } // 0x5F69A0
    std::int32_t Member(int group, int slot) const;                  // 0x5F69B0
    bool IsFollower(int group, std::int32_t ped) const;              // 0x5F69E0
    int CountMembers(int group) const;                             // 0x5F6A50
    // One CRT rand result, masked to 16 bits, and the runtime model indices (0x5F6950).
    static std::int32_t ObjectForPedToHold(std::uint32_t random,
                                         std::uint16_t smokeModel, std::uint16_t drinkModel);
    // Valid group/slot and nonempty ped handles are preconditions, as in the EXE.
    void AddMember(int group, std::int32_t ped, int slot, const MembershipServices& services); // 0x5F6AE0
    // From calls AddMember even for empty slots in the EXE; only fully populated sources are
    // defined there. It does not flush old members. Source == destination is supported.
    void CopyMembership(int group, int source, const MembershipServices& services); // 0x5F7FE0
    void FlushMembership(int group, const MembershipServices& services);           // 0x5FB160
    void AppointNewLeader(int group, const MembershipServices& services);          // 0x5FB240
    void ProcessMembership(int group, const MembershipServices& services);         // 0x5FBA60
    bool IsMember(int group, std::int32_t ped) const;                // 0x5F6A10
    bool IsLeader(int group, std::int32_t ped) const;                // 0x5F69C0
    // CPedGroups::GetPedsGroup (0x5F7E80): the first active group the ped is in, -1 for none.
    int GroupOf(std::int32_t ped) const;
    // A ped that left the world: every slot naming it is emptied (CEntity::CleanUpOldReference).
    void Forget(std::int32_t ped);
};

} // namespace sa
