/*
    Plugin-SDK file
    Authors: GTA Community. See more here
    https://github.com/DK22Pac/plugin-sdk
    Do not delete this comment block. Respect others' work!
*/
#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>

namespace sa {
struct PedListAttackTarget {
    bool taskExists{};
    bool targetExists{};
    std::int32_t type{};
};

// Required, read-only ped queries. No missing-service fallback. Ped handles must be valid.
struct PedListServices {
    std::function<bool(std::int32_t)> inCarOrEntering;
    std::function<bool(std::int32_t)> doesntListen;
    std::function<PedListAttackTarget(std::int32_t)> killPedOnFootTarget;
    std::function<bool(std::int32_t)> isMeleeWeapon;
};

struct PedListPoolSlot {
    std::int32_t ped{-1};
    std::int32_t type{};
};

// CPedList: explicit handles, -1 empty; no native pointer layout. Valid count is 0..30.
// Filters require nonempty entries in the counted prefix. See docs/notes/ped-list.ru.md.
struct SA_CORE_API PedList {
    static constexpr std::int32_t kCapacity = 30;
    std::int32_t count{};
    std::array<std::int32_t, kCapacity> members{};

    PedList();
    void Empty(); // 0x699DB0
    void BuildListFromGroup_NoLeader(const std::array<std::int32_t, 8>& group); // 0x699DD0
    void BuildListFromGroup_NotInCar_NoLeader(const std::array<std::int32_t, 8>& group,
                                              const PedListServices& services); // 0x69A340
    void BuildListOfPedsOfPedType(std::int32_t type, std::span<const PedListPoolSlot> pool); // 0x69A3B0
    void RemovePedsThatDontListenToPlayer(const PedListServices& services); // 0x69A420
    // Despite the native name this KEEPS only peds attacking the requested type.
    void RemovePedsAttackingPedType(std::int32_t type, const PedListServices& services); // 0x69A450
    void ExtractPedsWithGuns(PedList& source, const PedListServices& services); // 0x69A4C0

private:
    void Add(std::int32_t ped);
    void FillUpHoles();
    void ClearUnused();
};

struct PedListSphereQuery {
    Vector3 position{};
    float radius{};
    std::int32_t ignore{-1};
    bool buildings{}, vehicles{}, peds{}, objects{}, dummies{}, cameraIgnoreCertainObjects{};
};
using PedListSphereTest = std::function<std::int32_t(const PedListSphereQuery&)>;

// 0x6168E0 CPedPlacement::IsPositionClearOfCars: returns the entity, -1 for no hit,
// rather than a boolean saying "clear". The world service owns collision detection.
SA_CORE_API std::int32_t IsPositionClearOfCars(const Vector3& position, const PedListSphereTest& world);

struct PedListScanServices {
    std::function<bool(std::int32_t)> isAlive;
    std::function<void(std::int32_t scanner, std::int32_t mode, std::int32_t ped)> scanEntities;
};
// 0x5FFEF0 CPedScanner::ScanForPedsInRange. Scanner is an explicit host handle.
SA_CORE_API void ScanForPedsInRange(std::int32_t scanner, std::int32_t ped,
                                    const PedListScanServices& services);
} // namespace sa
