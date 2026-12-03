#include "PedGroups.h"

#include "PedPhysicsInternal.h" // x87 PC=24 with its wider exponent range.

// Adapted after reading gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Peds/PedGroup.cpp; original 1.0 US instructions are the behavioural reference.
namespace sa {
namespace {
void Remove(PedGroups& groups, int group, int slot, const PedGroups::MembershipServices& services) {
    services.removeMember(group, slot, groups.groups[group].members[slot]);
    groups.RemoveMemberAt(group, slot);
}

bool OutsideRange(const Vector3& follower, const Vector3& leader, float separation) {
    const auto round = pedphys::Round24;
    const double dx = round(static_cast<double>(follower.x) - leader.x);
    const double dy = round(static_cast<double>(follower.y) - leader.y);
    const double dz = round(static_cast<double>(follower.z) - leader.z);
    // 0x5FBB11..0x5FBB47: (z*z + y*y) + x*x, all on the x87 stack. Neither
    // squared subnormals nor huge finite coordinates become float zero/infinity here.
    const double distance = round(round(round(dz * dz) + round(dy * dy)) + round(dx * dx));
    const double limit = round(static_cast<double>(separation) * separation);
    return distance > limit; // Ordered and strictly greater; NaN does not remove a follower.
}
}

// CPedGroupMembership::GetObjectForPedToHold, 0x5F6950.
std::int32_t PedGroups::ObjectForPedToHold(std::uint32_t random,
                                          std::uint16_t smokeModel, std::uint16_t drinkModel) {
    const float fraction = static_cast<float>(random & 0xFFFFu) * 0x1p-15f;
    const auto percentage = static_cast<std::int32_t>(fraction * 100.0f);
    if (percentage < 33) { return smokeModel; }
    if (percentage < 66) { return drinkModel; }
    return -1;
}

// CPedGroupMembership::GetMember, 0x5F69B0.
std::int32_t PedGroups::Member(int group, int slot) const { return groups[group].members[slot]; }

// CPedGroupMembership::IsFollower, 0x5F69E0: leader duplicates do not suppress a follower hit.
bool PedGroups::IsFollower(int group, std::int32_t ped) const {
    if (ped == -1) { return false; }
    for (int slot = 0; slot < kLeader; ++slot) {
        if (groups[group].members[slot] == ped) { return true; }
    }
    return false;
}

// CPedGroupMembership::CountMembers, 0x5F6A50.
int PedGroups::CountMembers(int group) const {
    int count{};
    for (const auto ped : groups[group].members) { count += ped != -1; }
    return count;
}

// CPedGroupMembership::AddMember, 0x5F6AE0.
void PedGroups::AddMember(int group, std::int32_t ped, int slot, const MembershipServices& services) {
    groups[group].members[slot] = ped;
    services.registerReference(group, slot, ped);
    // The EXE also scans group 0's followers and discards the result (an old assertion).
    if (!services.isPlayer(ped)) { services.setDecisionMaker(ped, 0); }
}

// CPedGroupMembership::From, 0x5F7FE0. Metadata is copied after all AddMember effects.
void PedGroups::CopyMembership(int group, int source, const MembershipServices& services) {
    for (int slot = 0; slot < kSlots; ++slot) {
        AddMember(group, groups[source].members[slot], slot, services);
    }
    groups[group].membershipOwner = groups[source].membershipOwner;
    groups[group].maxSeparation = groups[source].maxSeparation;
}

// CPedGroupMembership::Flush, 0x5FB160.
void PedGroups::FlushMembership(int group, const MembershipServices& services) {
    for (int slot = 0; slot < kSlots; ++slot) {
        if (Member(group, slot) != -1) { Remove(*this, group, slot, services); }
    }
}

// CPedGroupMembership::AppointNewLeader, 0x5FB240.
void PedGroups::AppointNewLeader(int group, const MembershipServices& services) {
    if (Leader(group) != -1) { return; }
    for (int slot = 0; slot < kLeader; ++slot) {
        const auto ped = Member(group, slot);
        if (ped != -1) {
            Remove(*this, group, slot, services);
            AddMember(group, ped, kLeader, services);
            return;
        }
    }
}

// CPedGroupMembership::Process, 0x5FBA60.
void PedGroups::ProcessMembership(int group, const MembershipServices& services) {
    for (int slot = 0; slot < kSlots; ++slot) {
        const auto ped = Member(group, slot);
        if (ped != -1 && !services.isAlive(ped) &&
            !(slot == kLeader && services.isPlayer(ped))) {
            Remove(*this, group, slot, services);
        }
    }
    AppointNewLeader(group, services);
    const auto leader = Leader(group);
    if (leader == -1) { return; }
    for (int slot = 0; slot < kLeader; ++slot) {
        const auto ped = Member(group, slot);
        if (ped != -1 && !services.neverLeavesGroup(ped) &&
            OutsideRange(services.position(ped), services.position(leader), groups[group].maxSeparation) &&
            services.area(ped) == services.area(leader)) {
            Remove(*this, group, slot, services);
        }
    }
}
} // namespace sa
