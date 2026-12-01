#pragma once

#include "Collision.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

// Weapon damage to a vehicle as gta_sa.exe 1.0 US applies it: CVehicle::InflictDamage
// (0x6D7C90) with CVehicle::CanVehicleBeDamaged (0x6D1280) and CPhysical::CanPhysicalBeDamaged
// (0x5448B0). The calls into other systems (tyres, crimes, events, BlowUpCar, the wanted level)
// are reported in VehicleDamageEvents. docs/notes/weapons.ru.md has the details.
namespace sa {

// CPhysical::m_nPhysicalFlags (+0x40) bits the damage code reads.
namespace physical_flag {
inline constexpr std::uint32_t BulletProof = 0x40000, FireProof = 0x80000, CollisionProof = 0x100000,
    MeleeProof = 0x200000, Invulnerable = 0x400000, ExplosionProof = 0x800000;
}

// CanPhysicalBeDamaged: false for a weapon the flags make the entity proof against.
// fireExplosionOrBullet is set for the bullets, explosives and the molotov.
SA_CORE_API bool CanPhysicalBeDamaged(std::uint32_t physicalFlags, std::int32_t weapon, bool& fireExplosionOrBullet);

// The vehicle's fields InflictDamage reads and writes.
struct DamageVehicle {
    std::int32_t id{-1};
    std::uint8_t status{};               // m_nStatus (+0x36 >> 3): 0 player, 5 wrecked
    std::uint32_t physicalFlags{};
    bool canBeDamaged{true};             // vehicleFlags +0x42A bit 5
    bool lawEnforcer{};                  // +0x428 bit 0
    bool tyresDontBurst{};               // +0x42B bit 7
    bool rcVehicle{};                    // +0x42C bit 7
    bool petrolTankIsWeakPoint{};        // +0x42E bit 6
    std::int32_t vehicleType{};          // +0x590 (0 automobile, 9 bike)
    std::int32_t subType{};              // +0x594 (3 heli, 4 plane, 9 bike)
    std::int16_t modelId{};
    std::uint8_t appearance{1};          // GetVehicleAppearance (0x6D1080): 1 automobile
    bool hasDriver{};
    std::int32_t driverPedType{};        // m_pDriver->m_nPedType (6 cop)
    std::uint8_t maxPassengers{};        // +0x488
    std::array<bool, 8> passengers{};    // m_apPassengers[i] != nullptr
    float health{1000.0f};               // +0x4C0
    std::int32_t lastWeaponDamageType{-1}; // +0x508 (byte)
    std::int32_t lastDamageEntity{-1};   // +0x50C
    std::uint16_t bombTimer{};           // +0x4DE
    std::int32_t whoDetonatedMe{-1};     // +0x4E0
    std::int32_t explosionVictim{-1};    // CAutomobile +0x928
    std::uint8_t engineStatus{};         // CAutomobile damage manager +4
    Matrix matrix;                       // CPlaceable matrix
    Vector3 gasCap{};                    // the model's DUMMY_GAS_CAP position
};

// The damager and the player as InflictDamage sees them.
struct VehicleDamager {
    std::int32_t id{-1};                 // -1: no damager
    bool isPed{};                        // m_nType == ENTITY_TYPE_PED
    bool isPlayer{};                     // CPed::IsPlayer
    bool isFocusPlayerPed{};             // == FindPlayerPed()
    bool isFocusPlayerVehicle{};         // == FindPlayerVehicle()
    bool inBike{};                       // its m_pVehicle with sub type 9
};

struct VehicleDamageWorld {
    bool focusPlayerExists{true};
    bool focusPlayerVehicleExists{};     // FindPlayerVehicle() != nullptr
    bool focusPlayerAttachedToVehicle{}; // FindPlayerPed()->m_pAttachedTo == this vehicle
    float percentageProgress{};          // CStats::GetPercentageProgress
    std::function<std::int32_t()> rand;  // rand()
    // CVehicle::FindTyreNearestPoint (0x6D7BC0) for the hit's x and y.
    std::function<std::int32_t(float, float)> nearestTyre;
};

struct VehicleDamageEvents {
    bool havoc{};                        // CPlayerInfo: m_nHavocCaused += 2, m_fCurrentChaseValue += 1
    bool costStat{};                     // CStats::IncrementStat(0x7D, value)
    float costValue{};
    std::vector<std::pair<std::int32_t, bool>> tyreBursts; // BurstTyre(piece, flag)
    std::vector<std::int32_t> crimes;    // CCrime::ReportCrime type
    std::vector<std::int32_t> damageEvents; // CEventVehicleDamageWeapon: -1 driver, else passenger seat
    bool blownUp{};                      // BlowUpCar(damager, false)
    bool wantedLevel{};                  // FindPlayerPed()->SetWantedLevelNoDrop(1)
    bool engineStatusSet{};
};

// InflictDamage(damager, weapon, intensity, coords).
SA_CORE_API void InflictVehicleDamage(DamageVehicle& vehicle, const VehicleDamager& damager, std::int32_t weapon,
                                      float intensity, const Vector3& coords, const VehicleDamageWorld& world,
                                      VehicleDamageEvents& events);

}
