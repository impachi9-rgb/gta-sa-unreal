#pragma once

// An ambient ped walking the ped paths: CPathFind::FindNextNodeWandering (0x451B70, read in
// the gta_sa.exe 1.0 US disassembly) and CTaskComplexWander's node and direction handling
// (gta-reversed). docs/notes/traffic-ai.ru.md.

#include "PathFind.h"
#include "SaCoreExport.h"

#include <cstdint>

namespace sa {

// CPathFind::FindNextNodeWandering: from `origin` (kept while the ped is within max(its
// width, 7 m) of it, else the closest node of `type`) the linked node whose direction is
// closest to the eighth `direction` (0 north, 2 east); `outDirection` is the eighth of that
// link. Switched-off and no-wander (flags 0x400) nodes are entered only from one.
SA_CORE_API void FindNextNodeWandering(const PathFind& paths, PathType type, const Vector3& position,
                                       PathNodeAddress& origin, PathNodeAddress& target, std::uint8_t direction,
                                       std::uint8_t& outDirection);

// CPathFind::TakeWidthIntoAccountForWandering (0x4509A0): the node moved by up to
// 8 x width x 0.00775 m in x and y by the ped's random seed.
SA_CORE_API Vector3 TakeWidthIntoAccountForWandering(const PathFind& paths, PathNodeAddress node,
                                                     std::uint16_t randomSeed);

// An entity CTaskComplexWander::ScanForBlockedNode (0x66F4C0) tests a node against: the closest
// ped of the ped scanner or the closest vehicle of the vehicle scanner.
struct WanderBlocker {
    Vector3 position{};
    float boundRadius{};             // its CColModel's bounding sphere radius
};
// 0x66F4C0: the node point within the entity's bounding radius plus a metre of it (in xy).
SA_CORE_API bool ScanForBlockedNode(const Vector3& nodePoint, const WanderBlocker* entity);

// CPedIntelligence's CTaskComplexWanderStandard reduced to its walk: node to node with
// CTaskSimpleGoToPoint, a new direction now and then at junctions, a pause before turning
// back, and a wait at a red pedestrian light.
struct SA_CORE_API PedWander {
    PathNodeAddress lastNode, nextNode;
    std::uint8_t direction{};        // m_nDir, 0..7
    std::uint16_t randomSeed{};      // CEntity::m_nRandomSeed
    bool wanderSensibly{true};
    std::uint32_t lastUpdateDirFrame{0xFFFFFFFF};
    std::uint32_t waitUntil{};       // standing still (turning back, red light) until then
    Vector3 target{};
    bool hasTarget{};
    bool allNodesBlocked{};          // m_bAllNodesBlocked (+0x24 bit 3)
    bool goToAborted{};              // the go-to was asked to stop (MakeAbortable LEISURE, its +0x20 bit 1)
    bool scratchingHead{};           // CTaskSimpleScratchHead instead of the go-to

    // CTaskComplexWander::ScanForBlockedNode (0x671EF0): the node within 3 m of the ped and taken
    // by the closest ped or vehicle.
    bool ScanForBlockedNode(const PathFind& paths, const Vector3& position, PathNodeAddress node,
                            const WanderBlocker* closestPed, const WanderBlocker* closestVehicle) const;
    // CTaskComplexWander::ScanForBlockedNodes (0x674560), from ControlSubTask while the ped walks
    // to its next node: a blocked node stops the walk (the next Step picks the node after it), and
    // when the one after it is blocked too or leads back, the ped scratches its head first.
    // Returns true when the walk was stopped.
    bool ScanForBlockedNodes(const PathFind& paths, const Vector3& position, const WanderBlocker* closestPed,
                             const WanderBlocker* closestVehicle);

    // CTaskComplexWander::UpdateDir (0x669DA0).
    void UpdateDir(const PathFind& paths, const Vector3& position, std::uint32_t frameCounter);
    // One step: the point walked to, a new one once within `radius`. Returns false while
    // the ped stands.
    bool Step(const PathFind& paths, const Vector3& position, std::uint32_t frameCounter, std::uint32_t timeInMs,
              float radius = 0.5f);
};

// CTrafficLights::LightForPeds (0x49D400): 0 green, 1 amber, 2 red.
SA_CORE_API unsigned LightForPeds(std::uint32_t timeInMs);

}
