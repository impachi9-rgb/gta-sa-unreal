#include "SaVehicle.h"

void ASaVehicle::FightDamage(float Intensity, int32 Piece, int32 Damager, const sa::Vector3& Point,
                             const sa::Vector3& Direction, int32 Weapon)
{
    // CTaskSimpleFight::FightHitCar calls the virtual CAutomobile::VehicleDamage (+0xE0).
    if (!bDamage)
        return;
    const float HealthBefore = State.health;
    // The virtual VehicleDamage: CPlane's for a plane (it ignores melee weapons).
    if (Damage.subType == 4)
        sa::PlaneVehicleDamage(State, Damage, Intensity, Piece, Damager, Point, Direction, Weapon, DamageWorld,
                               DamageEvents);
    else
        sa::VehicleCollisionDamage(State, Damage, Intensity, Piece, Damager, Point, Direction, Weapon, DamageWorld,
                                   DamageEvents);
    if (State.health < HealthBefore)
    {
        // FightHitCar 0x61D353, after the virtual damage call.
        Damage.lastWeaponDamageType = static_cast<std::int8_t>(Weapon);
        Damage.lastDamageEntity = Damager;
    }
    ApplyDamageEvents();
}
