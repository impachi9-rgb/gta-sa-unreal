#include "BulletInfo.h"

#include "FollowCameraMath.h"

#include <cmath>

// CBulletInfo (0x735FD0 Initialise, 0x736010 AddBullet, 0x7360D0 Update) and CWeapon::FireSniper
// (0x73AAC0) from the gta_sa.exe 1.0 US disassembly; gta-reversed served as the map of names.
// The x87 runs at precision control 24 (docs/handoff-codex.ru.md), so every float operation
// rounds to float. docs/notes/sniper-shot.ru.md lists the addresses and what is left out.
namespace sa {

namespace {

using follow_camera::Bits;

constexpr std::uint8_t kTypeBuilding = 1, kTypeVehicle = 2, kTypePed = 3, kTypeObject = 4;
constexpr std::int32_t kPedStateDie = 0x36, kPedStateDead = 0x37;
constexpr std::int32_t kWeaponSniper = 0x22, kWeaponFlamethrower = 0x25;
constexpr float kRadToDeg = Bits(0x42652EE0);   // 0x859878
constexpr float kWorldLimit = 3000.0f;          // 0x859A90 / 0x859A94
constexpr float kBreakSmash = Bits(0x43170000); // 151.0, 0x872B58 and the immediate at 0x73659C
constexpr float kColDamageLimit = Bits(0x42C7CCCD); // 99.9, 0x86D6B0

void Add(BulletWorld& world, std::vector<BulletCallRecord>& calls, BulletCall call, std::int32_t bullet, std::int32_t entity,
         const ColPoint& point, std::int32_t a = 0, std::int32_t b = 0, float f = 0.0f, Vector3 u = {}, Vector3 v = {}) {
    BulletCallRecord r;
    r.call = call;
    r.bullet = bullet;
    r.entity = entity;
    r.a = a;
    r.b = b;
    r.f = f;
    r.u = u;
    r.v = v;
    r.point = point;
    calls.push_back(r);
    world.OnCall(r);
}

// CTimer::m_snTimeInMilliseconds as Update loads it: FILD of the signed dword, 2^32 added
// (a rounded FADD) when it reads negative (0x736116).
double TimeAsLoaded(std::uint32_t now) {
    const std::int32_t s = static_cast<std::int32_t>(now);
    if (s >= 0) {
        return static_cast<double>(s);
    }
    return static_cast<double>(static_cast<float>(static_cast<double>(s) + 4294967296.0));
}

// The bullet's creator is a ped attached to the entity it hit: the hit does nothing (0x73640B,
// 0x73655D).
bool CreatorRidesOn(const BulletCreator* creator, std::int32_t entity) {
    return creator && creator->isPed && creator->attachedTo == entity;
}

}

void BulletInfos::Initialise() {
    for (BulletInfo& b : bullets) {
        b = BulletInfo{};
        b.weaponType = 0;
        b.creator = -1;
        b.active = false;
    }
}

bool BulletInfos::AddBullet(std::int32_t creator, std::int32_t weaponType, std::int16_t damage, const Vector3& position,
                            const Vector3& velocity, std::uint32_t timeInMilliseconds) {
    // The first slot whose m_bExists is clear; with all eight flying the call fails (0x736030).
    std::int32_t index = 0;
    while (index < kCount && bullets[static_cast<std::size_t>(index)].active) {
        ++index;
    }
    if (index == kCount) {
        return false;
    }
    BulletInfo& b = bullets[static_cast<std::size_t>(index)];
    b.creator = creator;
    b.weaponType = weaponType;
    b.damage = damage;
    b.position = position;
    b.velocity = velocity;
    b.active = true;
    // (float)(int)(now + 1000): FILD of the dword sum (0x7360AD).
    b.destroyTime = static_cast<float>(static_cast<std::int32_t>(timeInMilliseconds + 1000u));
    return true;
}

void BulletInfos::Update(std::uint32_t timeInMilliseconds, float timeStep, BulletWorld& world,
                         std::vector<BulletCallRecord>& calls) {
    for (std::int32_t slot = 0; slot < kCount; ++slot) {
        BulletInfo& b = bullets[static_cast<std::size_t>(slot)];
        BulletCreator creatorInfo;
        BulletCreator* creator = nullptr;
        if (b.creator != -1) {
            creatorInfo = world.Creator(b.creator);
            creator = &creatorInfo;
            // 0x7360ED: a ped creator that is no longer in the pool is forgotten.
            if (creatorInfo.isPed && !creatorInfo.valid) {
                b.creator = -1;
                creator = nullptr;
            }
        }
        if (!b.active) {
            continue;
        }
        // 0x736116: the bullet's last frame once its time has passed; it still moves this frame.
        if (TimeAsLoaded(timeInMilliseconds) > static_cast<double>(b.destroyTime)) {
            b.active = false;
        }
        const Vector3 start = b.position;
        const float step = timeStep * 0.5f;
        Vector3 end{step * b.velocity.x + start.x, step * b.velocity.y + start.y, step * b.velocity.z + start.z};
        // 0x7361A8: out of the map (or on its edge) the bullet ends without a test.
        // The x87 compares let a NaN through.
        if (end.x <= -kWorldLimit || end.x >= kWorldLimit || end.y <= -kWorldLimit || end.y >= kWorldLimit) {
            b.active = false;
            continue;
        }
        ColPoint point;
        std::int32_t entity = -1;
        if (world.ProcessLineOfSight(start, end, point, entity, b.creator)) {
            world.CheckForShootingVehicleOccupant(entity, point, b.weaponType, start, end);
            const BulletEntity e = entity != -1 ? world.Entity(entity) : BulletEntity{};
            if (e.type == kTypePed) {
                if (e.pedState != kPedStateDie && e.pedState != kPedStateDead && entity != b.creator) {
                    // 0x7362CB: the ped's position minus the point, in 2D.
                    const float dx = e.position.x - point.point.x;
                    const float dy = e.position.y - point.point.y;
                    const std::int32_t direction = world.LocalDirection(entity, dx, dy);
                    Add(world, calls, BulletCall::DamageEvent, slot, entity, point, b.damage, point.pieceB,
                        static_cast<float>(direction & 0xFF));
                    Add(world, calls, BulletCall::Crime, slot, entity, point, e.pedType == 6 ? 5 : 4);
                    end = point.point;
                }
                if (world.Blood()) {
                    Add(world, calls, BulletCall::Blood, slot, entity, point, 8, 0, e.contactSurfaceBrightness);
                    if (e.pedState == kPedStateDead) {
                        // 0x73637F: the body is hit on the floor: animation 0x27 when an
                        // association with flag 0x800 is on the clump, else 0x24, group 0,
                        // blended in at 8.0 from time 0, flags & ~8 | 1.
                        Add(world, calls, BulletCall::DeadPedAnim, slot, entity, point, e.hasAssociation800 ? 0x27 : 0x24);
                    }
                    end = point.point;
                }
            } else if (e.type == kTypeVehicle) {
                if (!CreatorRidesOn(creator, entity)) {
                    if (point.pieceB >= 13 && point.pieceB <= 16) {
                        Add(world, calls, BulletCall::BurstTyre, slot, entity, point, point.pieceB);
                        Add(world, calls, BulletCall::TyreBurstFx, slot, entity, point);
                    } else {
                        // FILD of the sign-extended damage (0x736476).
                        Add(world, calls, BulletCall::InflictDamage, slot, entity, point, 0, 0, static_cast<float>(b.damage));
                        if (b.weaponType == kWeaponFlamethrower) {
                            Add(world, calls, BulletCall::StartFire, slot, entity, point);
                        } else if (world.SphereVisible(point.point, 1.0f)) {
                            Add(world, calls, BulletCall::ImpactFx, slot, entity, point, point.surfaceB, 8,
                                world.CurrentLighting(point.lightingB));
                        }
                    }
                }
            } else {
                if (world.SphereVisible(point.point, 1.0f)) {
                    Add(world, calls, BulletCall::ImpactFx, slot, entity, point, point.surfaceB, 8,
                        world.CurrentLighting(point.lightingB));
                }
                if (!CreatorRidesOn(creator, entity)) {
                    if (e.type == kTypeObject) {
                        if (e.colDamageEffect >= 200) {
                            // 0x73657F: objects that break when shot.
                            if (e.gunBreakMode == 1) {
                                Add(world, calls, BulletCall::ObjectDamage, slot, entity, point, 0, 0, kBreakSmash);
                            } else if (e.gunBreakMode == 2) {
                                Add(world, calls, BulletCall::ObjectDamage, slot, entity, point, 0, 0,
                                    e.smashMultiplier * kBreakSmash);
                            }
                        } else if (!(e.physicalFlags & 4) && e.colDamageMultiplier < kColDamageLimit) {
                            bool isStatic = e.isStatic;
                            if (isStatic && e.uprootLimit <= 0.0f) {
                                Add(world, calls, BulletCall::SetNotStatic, slot, entity, point);
                                isStatic = false;
                            }
                            if (!isStatic) {
                                const Vector3 force{-7.5f * point.normal.x, -7.5f * point.normal.y, -7.5f * point.normal.z};
                                Add(world, calls, BulletCall::ApplyMoveForce, slot, entity, point, 0, 0, 0.0f, force);
                            }
                        }
                        Add(world, calls, BulletCall::ObjectDamage, slot, entity, point, 0, 0, 50.0f);
                    } else if (e.type == kTypeBuilding && creator && creator->isPed && creator->hasPlayerData) {
                        Add(world, calls, BulletCall::LastBuildingShot, slot, entity, point, e.modelId);
                    }
                }
            }
            if (b.weaponType == kWeaponSniper) {
                // 0x7366CE: the hit's sound when the bullet meets the surface head on.
                Vector3 dir{end.x - start.x, end.y - start.y, end.z - start.z};
                follow_camera::Normalise(dir);
                const float dot = point.normal.x * dir.x + point.normal.z * dir.z + point.normal.y * dir.y;
                if (dot < 0.0f) {
                    const float angle = follow_camera::ToFloat(follow_camera::Asin(-dot) * static_cast<double>(kRadToDeg));
                    Add(world, calls, BulletCall::BulletHitAudio, slot, entity, point, point.surfaceB, 0, angle);
                }
            }
            Add(world, calls, BulletCall::Glass, slot, entity, point);
        }
        if (b.weaponType == kWeaponSniper) {
            Add(world, calls, BulletCall::HeliSniper, slot, entity, point, 0, 0, 0.0f, start, end);
        }
        b.position = end;
        if (entity != -1) {
            b.active = false;
        }
    }
}

SniperFireResult FireSniper(BulletInfos& bullets, const SniperFireInputs& in, std::int32_t& moonCounter) {
    SniperFireResult r;
    // 0x73AAF0: the player fires only from the first-person weapon cameras.
    if (in.firerIsFocusPlayer) {
        switch (in.activeCameraMode) {
        case 0x22: case 7: case 0x2E: case 8: case 0x33: case 0x2A: case 0x27: case 0x28: case 0x34:
            break;
        default:
            return r;
        }
    }
    r.fired = true;
    const Vector3 source = in.cameraSource;
    Vector3 front = in.cameraFront;
    // 0x73AB63: aimed at the moon (z * 0.145 - y * 0.9894 + x * 0 above 0.997), its size steps.
    const float moon = in.cameraFront.x * 0.0f + (in.cameraFront.z * Bits(0x3E147AE1) - in.cameraFront.y * Bits(0x3F7D4952));
    if (moon > Bits(0x3F7F3B64)) {
        moonCounter = (moonCounter + 1) & 7;
        r.moonShot = true;
    }
    follow_camera::Normalise(front);
    Vector3 velocity{front.x * 16.0f, front.y * 16.0f, front.z * 16.0f};
    r.bulletAdded = bullets.AddBullet(in.firer, in.weaponType, in.damage, source, velocity, in.timeInMilliseconds);
    // +0x598 is read whatever the firer is (0x73AC50).
    if (in.firerPedType == 0 || in.firerPedType == 1) {
        r.shake = true;
        r.shakePad = in.firerPedType;
        r.shakePosition = in.playerPosition;
    }
    if (in.firerType == 3) {
        r.crime = true;
        r.crimeCulprit = in.firer;
    } else if (in.firerType == 2 && in.vehicleDriver != -1) {
        r.crime = true;
        r.crimeCulprit = in.vehicleDriver;
    }
    r.silenced = in.weaponType == 0x17 || in.weaponType == 0x11;
    // 0x73AD23: the gun shot's line is the velocity (16 m a step) times 40, the whizz's the
    // direction times 40.
    r.shotStart = source;
    r.shotEnd = {velocity.x * 40.0f + source.x, source.y + velocity.y * 40.0f, velocity.z * 40.0f + source.z};
    follow_camera::Normalise(velocity);
    r.whizzStart = source;
    r.whizzEnd = {velocity.x * 40.0f + source.x, source.y + velocity.y * 40.0f, velocity.z * 40.0f + source.z};
    return r;
}

}
