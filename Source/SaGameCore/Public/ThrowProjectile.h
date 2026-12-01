#pragma once

#include "AnimManager.h"
#include "Collision.h"
#include "PedWeapons.h"
#include "WeaponInfo.h"
#include "SaCoreExport.h"

#include <cstdint>
#include <memory>

// Throwing a grenade, tear gas, a molotov or a satchel charge in gta_sa.exe 1.0 US, ported from
// the disassembly (gta-reversed is the map of names): CTaskSimpleThrowProjectile (vtable
// 0x86D790, 0x24 bytes), the part of CTaskSimplePlayerOnFoot::ProcessPlayerWeapon (0x6859A0) that
// starts and releases it for the player, and the thrown part of CWeapon::FireProjectile
// (0x741360). The launch itself is sa::projectile::ThrownLaunch (Projectile.h).
// docs/notes/projectiles.ru.md has the details.
namespace sa {

// The animation ids of the throw (the weapon info's animation group).
namespace throw_anim {
inline constexpr std::int32_t Start = 0xE4, Throw = 0xE5, ThrowUnder = 0xE6;
}

// CWeaponInfo flag WEAPONFLAGS_THROW (bit 8).
inline constexpr std::uint32_t kWeaponFlagThrow = 0x100;

// What the task reads of the ped and the frame.
struct ThrowPed {
    AnimBlendClump& clump;
    PedWeapons& weapons;         // the active slot; attackButtonCounter is CPlayerPedData +0x2C
    Vector3 position{};          // the ped's matrix position
    bool isPlayer{true};         // CPed::IsPlayer
};

class SA_CORE_API ThrowProjectileHost {
public:
    virtual ~ThrowProjectileHost() = default;
    // RwV3dTransformPoints of the offset by the matrix of the ped's bone node 6 (BONE_R_HAND).
    virtual Vector3 RightHandPoint(const Vector3& offset) = 0;
    // CWeapon::Fire(ped, &point, &point, nullptr, target, nullptr) of the active weapon.
    virtual void Fire(const Vector3& point, const Vector3* target) = 0;
    // The target entity's position (m_pTarget, for a task given one).
    virtual bool TargetPosition(std::int32_t, Vector3&) { return false; }
};

class SA_CORE_API ThrowProjectileTask {
public:
    // 0x61F660: CTaskSimpleThrowProjectile(target, position); the start time is now.
    ThrowProjectileTask(std::int32_t target, const Vector3& position, std::uint32_t nowMs);
    ~ThrowProjectileTask();
    ThrowProjectileTask(const ThrowProjectileTask&) = delete;
    ThrowProjectileTask& operator=(const ThrowProjectileTask&) = delete;

    // 0x62AF50: true when the task is over.
    bool ProcessPed(ThrowPed& ped, const AnimManager& anims, const WeaponInfoTable& weapons, std::uint32_t nowMs,
                    ThrowProjectileHost& host);
    // 0x61F810: button released (start the throw), a new target, a new position.
    bool ControlThrow(bool release, std::int32_t target, const Vector3* position, std::uint32_t nowMs);
    // 0x61F780 with ABORT_PRIORITY_* (2 immediate) and, for a CEventDamage, whether the event
    // knocks the ped off its feet (the event's +0x40 and +0x0C bytes, or its +0x25 bit 1).
    bool MakeAbortable(std::int32_t priority, bool damageEventStopsThrow);
    // FinishAnimThrowProjectileCB (0x61F890).
    void FinishAnim();

    bool aborting{};             // +0x08
    bool finished{};             // +0x09: the start clip is over
    bool started{};              // +0x0A: the button was released
    AnimBlendAssociation* anim{}; // +0x0C
    std::int32_t target{-1};     // +0x10
    Vector3 position{};          // +0x14
    std::uint32_t startTime{};   // +0x20, the hold time once started

private:
    void StartAnim(ThrowPed& ped, const AnimManager& anims, const WeaponInfoTable& weapons,
                   ThrowProjectileHost& host);  // 0x6259E0
};

// True when the association's callback is the task's FinishAnimThrowProjectileCB.
SA_CORE_API bool IsThrowCallback(const AnimBlendAssociation& association);

// The thrown-weapon part of ProcessPlayerWeapon (0x686360 .. 0x686572 and 0x6860A9's release),
// for a player with the PC's mouse aiming and nothing targeted.
struct PlayerThrowInputs {
    bool padWeapon{};            // CPad::GetWeapon(ped)
    bool padWeaponJustDown{};    // CPad::WeaponJustDown(ped)
    bool otherSecondaryTask{};   // the secondary attack slot holds a task that is not a throw
    std::uint32_t nowMs{};
};
struct PlayerThrowOutputs {
    bool created{};              // SetTaskSecondary(new CTaskSimpleThrowProjectile(nullptr, 0,0,0))
    bool released{};             // ControlThrow(true, ...) while the button is up
    bool abortOther{};           // the other secondary task: MakeAbortable(ped, ABORT_PRIORITY_URGENT)
};
SA_CORE_API PlayerThrowOutputs ProcessPlayerThrow(PedWeapons& weapons, bool sprinting,
                                                  std::unique_ptr<ThrowProjectileTask>& task,
                                                  const PlayerThrowInputs& in);

// The world FireProjectile's thrown part asks.
class SA_CORE_API ThrownFireWorld {
public:
    virtual ~ThrownFireWorld() = default;
    // CWorld::GetIsLineOfSightClear(from, to, buildings, vehicles, no peds, objects, no dummies,
    // not see-through, all objects) with CWorld::pIgnoreEntity = the ped.
    virtual bool LineOfSightClear(const Vector3& from, const Vector3& to) = 0;
    // CWorld::TestSphereAgainstWorld(point, 0.3, nullptr, peds only) (0x569E20): something hit.
    virtual bool SphereHitsPed(const Vector3& point, float radius) = 0;
};

struct ThrownFireResult {
    enum class Kind : std::uint8_t {
        Added,        // CProjectileInfo::AddProjectile(ped, type, position, force, nullptr, target)
        RemoveNotAdd, // RemoveNotAdd(ped, type, position): RemoveNotAddExplosion where the throw starts
        Nothing,
    };
    Kind kind{Kind::Nothing};
    Vector3 position{};
    float force{};
    Vector3 lineFrom{}, lineTo{}; // the line tested
    bool sphereTested{};
};

// CWeapon::FireProjectile (0x741360) for a thrown type (16, 17, 18, 39) fired by a ped (matrix
// position and forward). origin is the muzzle, moved as the exe moves it. The crime report, the
// interesting event and CEventGunShot that follow are the caller's.
SA_CORE_API ThrownFireResult FireThrownProjectile(std::int32_t type, const Vector3& pedPosition, const Vector3& pedForward,
                                                  Vector3& origin, float force, ThrownFireWorld& world);

// CProjectileInfo::RemoveNotAdd (0x737C00) and RemoveProjectile (0x7388F0) for the thrown types:
// the explosion type CExplosion::AddExplosion(nullptr, creator, type, position, 0, true, -1, false)
// makes, -1 for none (tear gas, a satchel left by RemoveProjectile).
SA_CORE_API std::int32_t RemoveNotAddExplosion(std::int32_t weapon);
SA_CORE_API std::int32_t RemoveProjectileExplosion(std::int32_t weapon);

} // namespace sa
