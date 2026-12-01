#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <cstdint>

namespace sa::projectile {

// The weapon types CProjectileInfo::AddProjectile (0x737C80) launches by throwing.
inline constexpr std::int32_t kGrenade = 16, kTeargas = 17, kMolotov = 18, kSatchel = 39;

// What AddProjectile reads from the creator for a thrown type.
struct Creator {
    bool hasMatrix = true;       // CPlaceable::m_matrix != nullptr (+0x14)
    Matrix matrix{};             // used only for the heading when hasMatrix
    float placementHeading = 0;  // m_placement.m_fHeading (+0x10) when there is no matrix
    std::uint8_t entityType = 3; // m_nType (+0x36 & 7): 2 vehicle, 3 ped
    std::int16_t modelIndex = 0; // +0x22
    Vector3 moveSpeed{};         // +0x44
};

// The launch state the switch of AddProjectile computes before the object is created.
struct Launch {
    Matrix matrix{};
    Vector3 moveSpeed{};
    std::uint32_t fuseTime = 0;  // CTimer::m_snTimeInMilliseconds + fuse (gaProjectileInfo +0xC)
    float elasticity = 0.75f;    // CObject +0x9C
    bool usesGravity = true;     // CPhysical flag bit 1 at +0x40
    bool explosiveFlag = false;  // 5 written to the local that sets CObject +0x160 (the object info)
};

// 0x737C80, the thrown branches only (grenade, teargas, molotov, remote satchel).
// Returns false for a type this port does not handle (rockets, bombs, the flare).
SA_CORE_API bool ThrownLaunch(const Creator& creator, std::int32_t type, Vector3 origin, float force,
                              std::uint32_t nowMs, Launch& out);

// One slot of gaProjectileInfo and its object, as CProjectileInfo::Update (0x738B20) reads them
// for a thrown type. The object's flight and bounce are CPhysical/CObject physics, not this.
struct ThrownState {
    std::int32_t type = kGrenade;
    std::uint32_t fuseTime = 0;     // +0xC, 0 = no fuse
    float elasticity = 0.5f;        // CObject +0x9C
    Vector3 moveSpeed{};            // CPhysical +0x44
    Vector3 position{};             // the object's position now
    Vector3 lastPosition{};         // +0x14, the position at the end of the previous Update
    bool hasCollided = false;       // CPhysical flags +0x40 bit 9
};

// What Update decides for the slot; the caller performs the world calls.
struct ThrownInputs {
    std::uint32_t nowMs = 0;
    std::int32_t random100 = 0;     // CGeneral::GetRandomNumberInRange(0, 100), drawn only for teargas
    bool hasCreator = false;
    Vector3 creatorPosition{};
    bool lineOfSightClear = true;   // CWorld::GetIsLineOfSightClear(last, now, 1,1,1,1,0,0,0)
    bool creatorIsPlayerPed = false;
    bool creatorHasDetonator = false; // weapon slot of type 40 holds type 40 with ammo
};

struct ThrownResult {
    bool remove = false;            // RemoveProjectile (0x7388F0): the explosion or the molotov fire
    bool choke = false;             // CWorld::SetPedsChoking(position, 6.0, creator)
    bool drewRandom = false;
    bool testedLineOfSight = false;
};

// 0x738B20, the per-slot branch for 16, 17, 18 and 39. Mutates state (elasticity, fuse,
// lastPosition). The satchel's attach to what it hit (0x54D690) is not ported.
SA_CORE_API ThrownResult UpdateThrown(ThrownState& state, const ThrownInputs& in);

} // namespace sa::projectile
