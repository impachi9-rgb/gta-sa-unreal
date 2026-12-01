#include "VehicleDamage.h"

#include <cmath>

// CVehicle::InflictDamage (0x6D7C90 .. 0x6D82BA) and the checks it calls, from the gta_sa.exe
// 1.0 US disassembly; gta-reversed served as the map of names.
namespace sa {

namespace {

// The exe compares entity pointers: a missing damager equals a missing player or vehicle.
bool IsFocusPlayerPed(const VehicleDamager& d, const VehicleDamageWorld& w) {
    return d.id < 0 ? !w.focusPlayerExists : d.isFocusPlayerPed;
}

bool IsFocusPlayerVehicle(const VehicleDamager& d, const VehicleDamageWorld& w) {
    return d.id < 0 ? !w.focusPlayerVehicleExists : d.isFocusPlayerVehicle;
}

// CVehicle::CanVehicleBeDamaged (0x6D1280).
bool CanVehicleBeDamaged(const DamageVehicle& v, const VehicleDamager& d, std::int32_t weapon,
                         const VehicleDamageWorld& w, bool& damageable) {
    if (!v.canBeDamaged) {
        return false;
    }
    if (v.status != 0 && (v.physicalFlags & physical_flag::Invulnerable) && !IsFocusPlayerPed(d, w)
        && !IsFocusPlayerVehicle(d, w)) {
        return false;
    }
    if (w.focusPlayerExists && IsFocusPlayerPed(d, w) && w.focusPlayerAttachedToVehicle) {
        return false;
    }
    damageable = false;
    if (!CanPhysicalBeDamaged(v.physicalFlags, weapon, damageable)) {
        return false;
    }
    // A player's vehicle below 250 health takes no more fire, explosion or bullet damage.
    return !(damageable && v.status == 0 && v.health < 250.0f);
}

// The tyre-burst chance (in 128) of a ped's weapon, the jump table at 0x6D82C0.
std::int32_t TyreBurstChance(std::int32_t weapon) {
    switch (weapon) {
    case 22: case 23: case 25: case 28: case 29: case 32: case 52: return 5;
    case 24: return 64;
    case 30: case 31: return 10;
    default: return 0;
    }
}

}

bool CanPhysicalBeDamaged(std::uint32_t flags, std::int32_t weapon, bool& fireExplosionOrBullet) {
    // 0x5448B0: the jump table at 0x544938 by weapon type (above 0x36 always damaged).
    fireExplosionOrBullet = false;
    using namespace physical_flag;
    const auto flagged = [&]() { fireExplosionOrBullet = true; return true; };
    if (weapon < 0 || weapon > 0x36) {
        return true;
    }
    if (weapon <= 15) {
        return !(flags & MeleeProof);
    }
    switch (weapon) {
    case 16: case 19: case 20: case 21: case 35: case 36: case 39: case 40: case 51:
        return (flags & ExplosionProof) ? false : flagged();
    case 18:
        return (flags & (ExplosionProof | FireProof)) ? false : flagged();
    case 22: case 23: case 24: case 25: case 26: case 27: case 28: case 29: case 30: case 31: case 32: case 33:
    case 34: case 38: case 52:
        return (flags & BulletProof) ? false : flagged();
    case 37:
        return !(flags & FireProof);
    case 49: case 50: case 54:
        return !(flags & CollisionProof);
    default:
        return true;
    }
}

void InflictVehicleDamage(DamageVehicle& v, const VehicleDamager& d, std::int32_t weapon, float intensity,
                          const Vector3& coords, const VehicleDamageWorld& w, VehicleDamageEvents& events) {
    bool damageable = false;
    if (!CanVehicleBeDamaged(v, d, weapon, w, damageable)) {
        return;
    }
    // 0x6D7CD4: the player's own vehicle takes half once the game is complete.
    if (v.status == 0 && w.percentageProgress >= 100.0f) {
        intensity = intensity * 0.5f;
    }
    if (intensity > 10.0f && (IsFocusPlayerPed(d, w) || IsFocusPlayerVehicle(d, w)) && v.status != 5) {
        events.havoc = true;
        events.costStat = true;
        events.costValue = static_cast<float>(w.rand() % 20 + 5);
    }

    // 0x6D7D8F: another ped's bullets may burst a tyre.
    if (d.id >= 0 && d.isPed && (v.vehicleType == 0 || v.vehicleType == 9)) {
        std::int32_t chance = TyreBurstChance(weapon);
        if (d.isPlayer) {
            chance = 0;
        }
        bool roll = false;
        if (d.inBike) {
            if (chance > 1) {
                chance = 1;
            }
            roll = chance != 0;
        } else if (!(v.modelId == 523 && v.hasDriver && v.driverPedType == 6)) {
            roll = chance != 0;
        }
        if (roll && !v.tyresDontBurst && (w.rand() & 0x7F) < chance) {
            if (v.vehicleType == 9) {
                events.tyreBursts.emplace_back((w.nearestTyre(coords.x, coords.y) + 13) & 0xFF, false);
            } else if (v.appearance == 1) {
                events.tyreBursts.emplace_back((w.nearestTyre(coords.x, coords.y) + 13) & 0xFF, true);
            }
        }
    }

    // 0x6D7E92: the player's shot at the petrol cap of a weak-tank vehicle.
    if (v.petrolTankIsWeakPoint && damageable && d.id >= 0 && d.isPed && d.isPlayer) {
        const Vector3& g = v.gasCap;
        if (g.x != 0.0f || g.y != 0.0f || g.z != 0.0f) {
            const Matrix& m = v.matrix;
            const Vector3 cap{m.up.x * g.z + m.forward.x * g.y + m.right.x * g.x + m.position.x,
                              m.up.y * g.z + m.right.y * g.x + m.forward.y * g.y + m.position.y,
                              m.up.z * g.z + m.right.z * g.x + m.forward.z * g.y + m.position.z};
            const Vector3 off{coords.x - cap.x, coords.y - cap.y, coords.z - cap.z};
            if (std::sqrt(off.x * off.x + off.y * off.y + off.z * off.z) < 0.25f) {
                intensity = v.health < 1100.0f ? v.health : 1100.0f;
            }
        }
    }

    // 0x6D7FDA: helicopters and planes take 40% from anything but explosives.
    if ((v.subType == 3 || v.subType == 4) && !v.rcVehicle && weapon != 0x33 && weapon != 0x10 && weapon != 0x13
        && weapon != 0x14) {
        intensity = intensity * 0.4f;
    }

    if (v.health > 0.0f) {
        v.lastWeaponDamageType = static_cast<std::int8_t>(weapon);
        if (d.id >= 0) {
            v.lastDamageEntity = d.id;
        }
        if (v.health > intensity) {
            const float before = v.health;
            v.health = v.health - intensity;
            if ((v.status == 0 || v.status == 2 || v.status == 3) && d.id >= 0 && d.isPed) {
                if (v.hasDriver) {
                    events.damageEvents.push_back(-1);
                }
                for (std::int32_t seat = 0; seat < v.maxPassengers && seat < 8; ++seat) {
                    if (v.passengers[static_cast<std::size_t>(seat)]) {
                        events.damageEvents.push_back(seat);
                    }
                }
            }
            // 0x6D8187: an automobile's engine catches fire when its health falls below 250.
            if (before >= 250.0f && v.health < 250.0f && v.vehicleType == 0) {
                v.engineStatus = 225;
                events.engineStatusSet = true;
                v.explosionVictim = d.id;
            }
        } else {
            v.health = 0.0f;
            if (IsFocusPlayerPed(d, w)) {
                if (v.subType == 3 && !v.rcVehicle) {
                    events.crimes.push_back(0xC);
                } else if (v.subType == 4 && !v.rcVehicle) {
                    events.crimes.push_back(0x10);
                } else {
                    events.crimes.push_back(0x14);
                }
            }
            if (weapon == 0x33) {
                // The exe's timer is (rand & 0x7FF) + 1000.
                v.bombTimer = static_cast<std::uint16_t>((w.rand() & 0x7FF) + 1000);
                v.whoDetonatedMe = d.id;
            } else {
                events.blownUp = true;
            }
        }
    }
    if (v.lawEnforcer && IsFocusPlayerPed(d, w)) {
        events.wantedLevel = true;
    }
}

}
