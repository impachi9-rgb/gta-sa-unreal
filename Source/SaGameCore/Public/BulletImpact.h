#pragma once

#include "Collision.h"
#include "SaCoreExport.h"
#include "WeaponInfo.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

// What a bullet does where it lands, as gta_sa.exe 1.0 US does it: CWeapon::DoBulletImpact
// (0x73B550). The calls into other systems (crimes, traces, stats, effects, events, the
// vehicle's InflictDamage, ObjectDamage, forces, the pad shake) are reported in order; the host
// carries them out. docs/notes/weapons.ru.md has the details.
namespace sa {

// What the code reads from the firer, the victim and the firer's targeted entity.
struct ImpactEntity {
    std::int32_t id{-1};                  // -1: none
    std::uint8_t type{};                  // CEntity::m_nType: 1 building, 2 vehicle, 3 ped, 4 object
    std::uint8_t status{};                // m_nStatus (+0x36 >> 3)
    Vector3 position{};
    std::int16_t modelId{};
    std::uint32_t physicalFlags{};        // +0x40
    float health{};                       // ped +0x540, vehicle +0x4C0, object +0x154
    // A ped.
    std::int32_t pedType{};
    bool isPlayer{};                      // CPed::IsPlayer
    bool hasPlayerData{};
    bool noCriticalHits{};                // +0x470 bit 12
    float contactSurfaceBrightness{};     // +0x12C
    const ImpactEntity* targeted{};       // m_pTargetedObject (the firer)
    bool sameGroupAsFirer{};              // CPedGroups::AreInSameGroup(this, firer)
    // A vehicle.
    bool canBeDamaged{true};              // vehicleFlags +0x42A bit 5
    float mass{};                         // +0x8C
    bool hasDriver{};
    std::uint8_t maxPassengers{};
    std::array<bool, 8> passengers{};
    // An object.
    std::uint8_t colDamageEffect{};       // +0x144
    std::int32_t gunBreakMode{};          // CObjectInfo +0x48
    float smashMultiplier{};              // CObjectInfo +0x34
    float colDamageMultiplier{};          // CObjectInfo +0x18
    float uprootLimit{};                  // CObjectInfo +0x14
    bool isStatic{};                      // CEntity::IsStatic
};

enum class ImpactCall : std::uint8_t {
    Crime,            // a: crime type; CCrime::ReportCrime(a, victim, firer)
    Trace,            // u: start, v: end; CBulletTraces::AddTrace
    StatIncrement,    // a: stat, f: value
    BurstTyre,        // entity, a: piece, b: flag (the victim or the firer's targeted vehicle)
    WeaponHitStat,    // CStats::UpdateStatsWhenWeaponHit(weapon)
    BulletHitAudio,   // a: surface, f: angle in degrees; AudioEngine.ReportBulletHit
    DamageEvent,      // a: damage, b: piece, f: local direction; CWeapon::GenerateDamageEvent
    Blood,            // a: amount, f: brightness; g_fx.AddBlood(point, normal, ..)
    Glass,            // CGlass::WasGlassHitByBullet(victim, point)
    ImpactFx,         // a: surface, b: count, f: lighting; g_fx.AddBulletImpact(point, normal, ..)
    TyreBurstFx,      // g_fx.AddTyreBurst(point, normal)
    VehicleEvent,     // a: -1 driver or passenger seat; CEventVehicleDamageWeapon
    InflictDamage,    // f: damage; CVehicle::InflictDamage(firer, weapon, f, point)
    ApplyForce,       // u: force, v: offset; CPhysical::ApplyForce(u, v, true)
    LastBuildingShot, // a: model; CPlayerPedData +0x9C
    ObjectDamage,     // f: amount; CObject::ObjectDamage(f, point, normal, firer, weapon)
    SetNotStatic,     // SetIsStatic(false), AddToMovingList
    Shake,            // a: pad (ped type), u: player position; StartShake_Distance(240, 128, ..)
};

struct ImpactCallRecord {
    ImpactCall call{};
    std::int32_t entity{-1};              // the entity the call acts on, where it is not the victim
    std::int32_t a{}, b{};
    float f{};
    Vector3 u{}, v{};
};

// The world state and the systems the code queries.
struct BulletImpactWorld {
    float statBulletsFired{};              // CStats 0x7E
    float statBulletsThatHit{};            // CStats 0x80
    bool blood{true};                      // CLocalisation::Blood
    std::int32_t processingLevel{};        // g_LoadMonitor (0xB7298C): forces below 2
    std::int16_t activeCameraMode{4};
    Vector3 focusPlayerPosition{};         // FindPlayerPed()'s position (the shake)
    std::function<bool(const Vector3&)> sphereVisible;  // TheCamera.IsSphereVisible(point, 1)
    std::function<float(std::uint8_t)> currentLighting; // CColLighting::GetCurrentLighting(x, 0.5)
    std::function<bool(std::int32_t)> burstTyre;        // the vehicle's BurstTyre(piece, true)
    // CPed::GetLocalDirection(start - position, 2D) of the victim.
    std::function<std::int32_t(float, float)> localDirection;
    // CWeapon::GenerateDamageEvent(victim, firer, weapon, damage, piece, direction).
    std::function<bool(std::int32_t, std::int32_t, std::int32_t)> damageEvent;
};

// DoBulletImpact(firer, victim, start, end, hit, incrementalHit) of a weapon of type weaponType.
// info is GetWeaponInfo(weaponType, the firer's GetWeaponSkill) for a ped firer, else the std
// row; victim null: the bullet hit nothing.
SA_CORE_API void DoBulletImpact(const WeaponInfo& info, std::int32_t weaponType, const ImpactEntity& firer,
                                ImpactEntity* victim, const Vector3& start, const Vector3& end, const ColPoint& hit,
                                std::int32_t incrementalHit, BulletImpactWorld& world,
                                std::vector<ImpactCallRecord>& calls);

}
