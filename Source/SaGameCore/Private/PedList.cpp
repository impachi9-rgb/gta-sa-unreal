#include "PedList.h"

#include <algorithm>

// Adapted from gtasa-pc-matching@56dc8a66628fdc55817d1a0b57ecf75c76db7af8,
// src/Game/Task/TaskAllocator/formation.cpp, src/Game/Peds/pedplacement.cpp and
// src/Game/Peds/PedIntelligence.cpp. Preserve the EXE's count and capacity quirks.
namespace sa {
PedList::PedList() { Empty(); }

// CPedList::Empty, 0x699DB0 (the reviewed image jumps through 0x407E60).
void PedList::Empty() {
    count = 0;
    members.fill(-1);
}

void PedList::Add(std::int32_t ped) {
    if (count < kCapacity) { members[count++] = ped; }
}

void PedList::ClearUnused() {
    std::fill(members.begin() + count, members.end(), -1);
}

// 0x699E20: compact all 30 slots, not just count; do not recalculate count.
void PedList::FillUpHoles() {
    std::int32_t write{};
    for (const auto ped : members) {
        if (ped != -1) { members[write++] = ped; }
    }
    std::fill(members.begin() + write, members.end(), -1);
}

// CPedList::BuildListFromGroup_NoLeader, 0x699DD0.
void PedList::BuildListFromGroup_NoLeader(const std::array<std::int32_t, 8>& group) {
    count = 0;
    for (std::int32_t slot = 0; slot < 7; ++slot) {
        if (group[slot] != -1) { Add(group[slot]); }
    }
    ClearUnused();
}

// CPedList::BuildListFromGroup_NotInCar_NoLeader, 0x69A340.
void PedList::BuildListFromGroup_NotInCar_NoLeader(const std::array<std::int32_t, 8>& group,
                                                  const PedListServices& services) {
    count = 0;
    for (std::int32_t slot = 0; slot < 7; ++slot) {
        const auto ped = group[slot];
        if (ped != -1 && !services.inCarOrEntering(ped)) { Add(ped); }
    }
    ClearUnused();
}

// CPedList::BuildListOfPedsOfPedType, 0x69A3B0: last pool slot first, keep the first 30 matches.
void PedList::BuildListOfPedsOfPedType(std::int32_t type, std::span<const PedListPoolSlot> pool) {
    count = 0;
    for (auto it = pool.rbegin(); it != pool.rend(); ++it) {
        if (it->ped != -1 && it->type == type) { Add(it->ped); }
    }
    ClearUnused();
}

// CPedList::RemovePedsThatDontListenToPlayer, 0x69A420: snapshot the original count.
void PedList::RemovePedsThatDontListenToPlayer(const PedListServices& services) {
    const auto originalCount = count;
    for (std::int32_t i = 0; i < originalCount; ++i) {
        if (services.doesntListen(members[i])) { members[i] = -1; --count; }
    }
    FillUpHoles();
}

// CPedList::RemovePedsAttackingPedType, 0x69A450. The name is misleading: nonmatches leave.
void PedList::RemovePedsAttackingPedType(std::int32_t type, const PedListServices& services) {
    const auto originalCount = count;
    for (std::int32_t i = 0; i < originalCount; ++i) {
        const auto target = services.killPedOnFootTarget(members[i]);
        if (!target.taskExists || !target.targetExists || target.type != type) {
            members[i] = -1;
            --count;
        }
    }
    FillUpHoles();
}

// CPedList::ExtractPedsWithGuns, 0x69A4C0. Keep the shrinking loop bound and alias behavior.
void PedList::ExtractPedsWithGuns(PedList& source, const PedListServices& services) {
    for (std::int32_t i = 0; i < source.count; ++i) {
        if (!services.isMeleeWeapon(source.members[i])) {
            Add(source.members[i]); // A full destination still removes the source member.
            source.members[i] = -1;
            --source.count;
        }
    }
    source.FillUpHoles();
}

// CPedPlacement::IsPositionClearOfCars, 0x6168E0.
std::int32_t IsPositionClearOfCars(const Vector3& position, const PedListSphereTest& world) {
    return world({position, 0.25f, -1, false, true, false, false, false, false});
}

// CPedScanner::ScanForPedsInRange, 0x5FFEF0.
void ScanForPedsInRange(std::int32_t scanner, std::int32_t ped, const PedListScanServices& services) {
    if (services.isAlive(ped)) { services.scanEntities(scanner, 1, ped); }
}
} // namespace sa
