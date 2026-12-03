#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <array>
#include <functional>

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

// One registry slot reuses ThrownState's type/fuse/lastPosition. The object's live position
// is resolved by the host, as in the EXE; all handles are explicit (-1 means absent).
struct RegistrySlot {
    ThrownState flight{};
    std::int32_t object{-1};
    std::int32_t owner{-1};
    std::int32_t target{-1};
    std::int32_t fx{-1};
    bool active{};
};

struct DetonatorExplosion {
    std::int32_t victim{-1};
    std::int32_t owner{-1};
    std::int32_t type{}; // grenade explosion, 0
    Vector3 position{};
    std::uint32_t delay{};
    bool makeSound{true};
    float cameraShake{-1.0f};
    bool invisible{};
};

// Required services. Callbacks perform the host effects, without mutating registry slots.
struct RegistryServices {
    std::function<Vector3(std::int32_t object)> position;
    std::function<void(std::int32_t fx)> killFx;
    std::function<void(std::int32_t fx)> destroyFx;
    std::function<void(std::int32_t object)> clearObjectBlip;
    std::function<void(std::int32_t object)> removeFromWorld;
    std::function<void(std::int32_t object)> deleteObject;
    std::function<void(std::int32_t object)> markForRemoval;
    std::function<void(const DetonatorExplosion&)> explode;
};

class SA_CORE_API Registry {
public:
    static constexpr std::size_t kCapacity = 32;
    std::array<RegistrySlot,kCapacity> slots{};

    void Initialise(); // 0x737B40; preserve target/old coordinates, no external cleanup.
    void RemoveFXSystem(std::size_t index, bool instantly, const RegistryServices& services); // 0x737B80
    void Shutdown(const RegistryServices& services); // 0x737BC0: FX only, even on inactive slots.
    RegistrySlot& GetProjectileInfo(std::size_t index); // 0x737BF0
    void RemoveDetonatorProjectiles(const RegistryServices& services); // 0x738860
    bool IsProjectileInRange(const Vector3& minimum, const Vector3& maximum, bool remove,
                             const RegistryServices& services); // 0x739860
    void RemoveAllProjectiles(const RegistryServices& services); // 0x7399B0
    bool RemoveIfThisIsAProjectile(std::int32_t object, const RegistryServices& services); // 0x739A40

private:
    void Remove(std::size_t index, bool instantly, const RegistryServices& services);
};

} // namespace sa::projectile
