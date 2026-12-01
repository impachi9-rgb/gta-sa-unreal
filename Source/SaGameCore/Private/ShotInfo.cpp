#include "ShotInfo.h"

#include "Fire.h"
#include "FollowCameraMath.h"
#include "PedPhysicsInternal.h"

#include <cmath>

// CShotInfo and CWeapon::FireAreaEffect of gta_sa.exe 1.0 US, from the disassembly. The x87
// runs with the precision control at 24 bits: every fadd/fmul/fsub/fdiv is a float operation;
// fsin/fcos/fptan/fpatan and the CRT pow are not rounded until the next one.
namespace sa {

namespace {

using follow_camera::Bits;

constexpr std::int32_t kSpraycan = 41, kExtinguisher = 42, kFlamethrower = 37;
constexpr std::uint32_t kSlowsDown = 0x10000, kRandSpeed = 0x20000, kExpands = 0x80000;

// CVector::Normalise (0x59C910).
void Normalise(Vector3& v) { follow_camera::Normalise(v); }

// FILD of CTimer::m_snTimeInMilliseconds, with FADD 2^32 when it reads negative (0x739EB6):
// the load is exact, the addition rounds to 24 bits.
double TimeAsX87(std::uint32_t time) {
    if (static_cast<std::int32_t>(time) >= 0) {
        return static_cast<double>(time);
    }
    return static_cast<double>(static_cast<float>(static_cast<double>(static_cast<std::int32_t>(time)) + 4294967296.0));
}

} // namespace

std::int32_t AreaShotWorld::SprayPaintWorld(const Vector3&, Vector3&, float) { return 0; }
void AreaShotWorld::FrontendAudio(std::int32_t) {}
bool AreaShotWorld::TryToStartCreepingFire(const Vector3&) { return false; }

// CShotInfo::Shutdown (0x739C20) is a bare RET: the pool has nothing to free.
// 0x739B60: every shot gets type 22, nothing else, radius 1; the spread table runs from -0.05 by
// 0.005 (each sum rounded to float).
void ShotInfos::Initialise() {
    for (ShotInfo& shot : shots) {
        shot = ShotInfo{};
    }
    float value = Bits(0xBD4CCCCD); // -0.05 (0x85901C)
    for (float& entry : spread) {
        entry = value;
        value = value + Bits(0x3BA3D70A); // 0.005 (0x858B4C)
    }
}

// 0x739C30.
bool ShotInfos::AddShot(std::int32_t creator, std::int32_t weapon, const WeaponInfo& info, const Vector3& start,
                        const Vector3& end, AreaShotWorld& world) {
    std::size_t slot = 0;
    if (shots[0].exist) {
        while (slot < shots.size() && shots[slot].exist) {
            ++slot;
        }
        if (slot == shots.size()) {
            return false;
        }
    }
    ShotInfo& shot = shots[slot];
    shot.areaAffected = {end.x - start.x, end.y - start.y, end.z - start.z};
    shot.startPosition = start;
    shot.weaponType = weapon;
    shot.exist = true;
    shot.executed = false;
    shot.radius = info.radius;
    if (info.spread != 0.0f) {
        // The z spread is not scaled by m_fSpread (0x739D4C).
        shot.areaAffected.x = spread[static_cast<std::size_t>(world.Rand() % 20)] * info.spread + shot.areaAffected.x;
        shot.areaAffected.y = spread[static_cast<std::size_t>(world.Rand() % 20)] * info.spread + shot.areaAffected.y;
        shot.areaAffected.z = spread[static_cast<std::size_t>(world.Rand() % 20)] + shot.areaAffected.z;
    }
    Normalise(shot.areaAffected);
    float speed = info.speed;
    if (info.Has(kRandSpeed)) {
        speed = info.speed + spread[static_cast<std::size_t>(world.Rand() % 20)];
    }
    shot.areaAffected = {speed * shot.areaAffected.x, speed * shot.areaAffected.y, speed * shot.areaAffected.z};
    shot.creator = creator;
    // ftol(lifespan + time) as int, stored as float (0x739DB0).
    double sum;
    if (static_cast<std::int32_t>(world.timeInMilliseconds) >= 0) {
        sum = static_cast<double>(static_cast<float>(static_cast<double>(info.lifespan) +
                                                     static_cast<double>(world.timeInMilliseconds)));
    } else {
        const float time = static_cast<float>(TimeAsX87(world.timeInMilliseconds));
        sum = static_cast<double>(info.lifespan + time);
    }
    const std::int64_t whole = static_cast<std::int64_t>(std::trunc(sum));
    shot.destroyTime = static_cast<float>(static_cast<std::int32_t>(static_cast<std::uint32_t>(whole)));
    return true;
}

// 0x739E60.
void ShotInfos::Update(const WeaponInfoTable& weapons, AreaShotWorld& world) {
    const float step = world.timeStep;
    for (std::size_t index = 0; index < shots.size(); ++index) {
        ShotInfo& shot = shots[index];
        if (shot.creator != -1 && world.IsPed(shot.creator) && !world.IsValidPed(shot.creator)) {
            shot.creator = -1;
        }
        if (!shot.exist) {
            continue;
        }
        const WeaponInfo* found = weapons.Get(shot.weaponType);
        const std::uint32_t flags = found ? found->flags : 0;
        // The shot still acts on the step it expires.
        if (TimeAsX87(world.timeInMilliseconds) > static_cast<double>(shot.destroyTime)) {
            shot.exist = false;
        }
        if (flags & kSlowsDown) {
            // pow(0.96 as a double, step), each product rounded once.
            const double factor = std::pow(0.9599999785423279, static_cast<double>(step));
            shot.areaAffected.x = pedphys::MulPow(factor, shot.areaAffected.x);
            shot.areaAffected.y = pedphys::MulPow(factor, shot.areaAffected.y);
            shot.areaAffected.z = pedphys::MulPow(factor, shot.areaAffected.z);
        }
        if (flags & kExpands) {
            shot.radius = step * Bits(0x3D99999A) + shot.radius; // 0.075 (0x8714A8)
        }
        shot.startPosition.x = step * shot.areaAffected.x + shot.startPosition.x;
        shot.startPosition.y = step * shot.areaAffected.y + shot.startPosition.y;
        shot.startPosition.z = step * shot.areaAffected.z + shot.startPosition.z;
        if (shot.creator != -1) {
            const float reach = shot.radius < 1.0f ? 1.0f : shot.radius; // compared with the squared distance
            const std::array<std::int32_t, 16> nearby = world.NearbyPeds(shot.creator);
            for (std::int32_t slot = 15; slot >= 0; --slot) {
                const std::int32_t ped = nearby[static_cast<std::size_t>(slot)];
                ShotPed p;
                if (ped == -1 || !world.ReadPed(ped, p) || p.inVehicle) {
                    continue;
                }
                const float dx = p.position.x - shot.startPosition.x;
                const float dy = p.position.y - shot.startPosition.y;
                const float dz = p.position.z - shot.startPosition.z;
                if ((p.physicalFlags & 0x80000u) != 0 || !p.inControl) {
                    continue;
                }
                if (!(dz * dz + dy * dy + dx * dx < reach)) {
                    continue;
                }
                if (shot.weaponType == kSpraycan || shot.weaponType == kExtinguisher) {
                    if (!shot.executed) {
                        const Vector3 from = world.Position(shot.creator);
                        const std::int32_t direction = world.LocalDirection(ped, from.x - p.position.x,
                                                                            from.y - p.position.y);
                        const std::int32_t damage = found ? static_cast<std::int16_t>(found->damage) : 0;
                        world.GenerateDamageEvent(ped, shot.creator, shot.weaponType, damage, 3, direction);
                        shot.executed = true;
                    }
                } else {
                    world.StartFireOnPed(ped, shot.creator);
                }
            }
        }
        if (shot.weaponType == kSpraycan) {
            if (!shot.executed) {
                Vector3 normal{};
                const std::int32_t painted = world.SprayPaintWorld(shot.startPosition, normal, shot.radius);
                if (painted != 0) {
                    shot.executed = true;
                    Vector3& a = shot.areaAffected;
                    const float dot = normal.y * a.y + normal.z * a.z + normal.x * a.x;
                    const float ny = normal.y * dot;
                    const float nz = normal.z * dot;
                    a.x = a.x - normal.x * dot;
                    a.y = a.y - ny;
                    a.z = a.z - nz;
                    a = {a.x + a.x, a.y + a.y, a.z + a.z};
                    if (painted == 2 && shot.creator == world.playerPed) {
                        world.FrontendAudio(0x2B);
                    }
                }
            }
        } else if (shot.weaponType == kExtinguisher) {
            if (!shot.executed && world.ExtinguishPointWithWater(shot.startPosition, shot.radius, 2.0f)) {
                shot.executed = true;
            }
        } else {
            if (((world.frameCounter + static_cast<std::uint32_t>(index)) & 3u) == 0) {
                world.SetCarsOnFire(shot.startPosition, 4.0f, shot.creator);
            }
            world.SetWorldOnFire(shot.startPosition, Bits(0x3DCCCCCD), shot.creator); // 0.1
        }
    }
}

// 0x73E800 up to AddShot.
void AreaEffectLine(const WeaponInfo& stdInfo, const AreaEffectFirer& firer, const Vector3& effectPosition,
                    Vector3& end, Vector3& direction) {
    const Vector3 origin = effectPosition;
    if (firer.hasTargetEntity || firer.hasTargetPosition) {
        // GetAngleBetweenPoints runs here, its result is not used on this path.
        const Vector3 target = firer.hasTargetPosition ? firer.targetPosition : firer.targetEntityPoint;
        direction = {target.x - origin.x, target.y - origin.y, target.z - origin.z};
        Normalise(direction);
        end = target;
        return;
    }
    if (firer.isPlayerPed && firer.using3rdPersonMouseCam) {
        const Vector3 source = firer.cameraSource, target = firer.cameraTarget;
        // operator/(CVector, float) (0x4119D0): the reciprocal is rounded to float first.
        const float reciprocal = 1.0f / stdInfo.weaponRange;
        direction = {(target.x - source.x) * reciprocal, (target.y - source.y) * reciprocal,
                     (target.z - source.z) * reciprocal};
        end = target;
        return;
    }
    // The heading in degrees (0x859878, 57.29578) back to radians (0x872C60, 0.01745322).
    float degrees;
    if (firer.hasMatrix) {
        degrees = pedphys::MulPow(std::atan2(-static_cast<double>(firer.forward.x), static_cast<double>(firer.forward.y)),
                                  Bits(0x42652EE0));
    } else {
        degrees = firer.placementHeading * Bits(0x42652EE0);
    }
    const float radians = degrees * Bits(0x3C8EFA0C);
    direction = {-static_cast<float>(std::sin(static_cast<double>(radians))),
                 static_cast<float>(std::cos(static_cast<double>(radians))), 0.0f};
    if (firer.isPed && firer.hasPlayerData) {
        direction.z = -static_cast<float>(std::tan(static_cast<double>(firer.lookPitch)));
        Normalise(direction);
    }
    end = {direction.x + origin.x, direction.y + origin.y, origin.z + direction.z};
}

void AreaEffectCreepingFire(std::int32_t weapon, const Vector3& effectPosition, AreaEffectResult& result,
                            AreaShotWorld& world) {
    if (weapon != kFlamethrower || (world.Rand() & 3) != 2) {
        return;
    }
    // rand * (1/32767) * 2.5 + 3.5 along the direction (0x73EB6B).
    float distance = static_cast<float>(world.Rand()) * Bits(0x38000100);
    distance = distance * 2.5f;
    distance = distance + 3.5f;
    const Vector3& d = result.direction;
    const float x = d.x * distance + effectPosition.x;
    const float y = d.y * distance + effectPosition.y;
    const float z = d.z * distance + effectPosition.z;
    result.creepingFireTried = true;
    result.creepingFirePosition = {x, y, z + 0.5f};
    result.creepingFireStarted = world.TryToStartCreepingFire(result.creepingFirePosition);
}

AreaEffectResult FireAreaEffect(std::int32_t weapon, const WeaponInfoTable& weapons, const AreaEffectFirer& firer,
                                const Vector3& effectPosition, ShotInfos& shots, AreaShotWorld& world) {
    AreaEffectResult result;
    const WeaponInfo* found = weapons.Get(weapon);
    if (!found) {
        return result;
    }
    AreaEffectLine(*found, firer, effectPosition, result.end, result.direction);
    result.start = effectPosition;
    result.shotAdded = shots.AddShot(firer.id, weapon, *found, result.start, result.end, world);
    result.effect = weapon == kFlamethrower ? "flamethrower" : weapon == kSpraycan ? "spraycan"
                  : weapon == kExtinguisher ? "extinguisher" : nullptr;
    AreaEffectCreepingFire(weapon, effectPosition, result, world);
    return result;
}

// CFireManager::ExtinguishPointWithWater (0x5394C0): every fire in reach loses
// strength · 0.02 · step, sheds two steam particles and is marked as being put out; a fire below
// zero goes out, one whose whole strength changes gets the FX of the new strength.
bool FireManager::ExtinguishPointWithWater(const Vector3& point, float radius, float strength, FireWorld& world,
                                           std::vector<Vector3>* steam) {
    bool any = false;
    for (std::size_t index = 0; index < fires.size(); ++index) {
        Fire& f = fires[index];
        if (!f.Active()) {
            continue;
        }
        const float dz = point.z - f.position.z;
        const float dy = point.y - f.position.y;
        const float dx = point.x - f.position.x;
        if (!(radius * radius > dx * dx + dy * dy + dz * dz)) {
            continue;
        }
        const float before = f.strength;
        f.strength = f.strength - strength * Bits(0x3CA3D70A) * world.timeStep;
        Vector3 particle = f.position;
        particle.x = static_cast<float>((world.Rand() & 0xFF) - 0x80) * Bits(0x3C23D70A) + particle.x;
        particle.y = static_cast<float>((world.Rand() & 0xFF) - 0x80) * Bits(0x3C23D70A) + particle.y;
        particle.z = static_cast<float>(world.Rand() & 0xFF) * Bits(0x3BA3D70A) + particle.z;
        if (steam) {
            // FxSystem_c::AddParticle of g_fx's smoke system, twice, at the same point.
            steam->push_back(particle);
        }
        f.flags = static_cast<std::uint8_t>(f.flags | fire_flag::BeingExtinguished);
        if (f.strength < 0.0f) {
            Extinguish(static_cast<std::int32_t>(index), world);
        } else if (static_cast<std::int32_t>(f.strength) != static_cast<std::int32_t>(before)) {
            CreateFxForStrength(static_cast<std::int32_t>(index), world);
        }
        any = true;
    }
    return any;
}

// 0x739DE0: the zero vector is written first; index is a byte the executable scales by 0x2C
// without a bound, so an index past the hundred shots reads whatever follows the pool there. Its
// callers pass a pool index; the port answers false past the pool instead of reading on.
bool ShotInfos::GetFlameThrowerShotPosn(std::uint8_t index, Vector3& position) const {
    position = Vector3{0.0f, 0.0f, 0.0f};
    if (index >= shots.size()) { return false; }
    const ShotInfo& shot = shots[index];
    if (!shot.exist || shot.weaponType != 37) { return false; }
    position = shot.startPosition;
    return true;
}

} // namespace sa
