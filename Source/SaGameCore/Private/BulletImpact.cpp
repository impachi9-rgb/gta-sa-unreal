#include "BulletImpact.h"

#include "FollowCameraMath.h"

#include <cmath>

// CWeapon::DoBulletImpact (0x73B550 .. 0x73C1CD) from the gta_sa.exe 1.0 US disassembly;
// gta-reversed served as the map of names. Where the two differ the exe is followed (see
// docs/notes/weapons.ru.md).
namespace sa {

namespace {

constexpr std::uint8_t kTypeBuilding = 1, kTypeVehicle = 2, kTypePed = 3, kTypeObject = 4;
constexpr std::uint8_t kStatusWrecked = 5;
constexpr float kRadToDeg = follow_camera::Bits(0x42652EE0); // 0x859878

bool IsWheel(std::uint8_t piece) { return piece >= 13 && piece <= 16; }

void Add(std::vector<ImpactCallRecord>& calls, ImpactCall call, std::int32_t a = 0, std::int32_t b = 0, float f = 0.0f,
         Vector3 u = {}, Vector3 v = {}, std::int32_t entity = -1) {
    ImpactCallRecord r;
    r.call = call;
    r.entity = entity;
    r.a = a;
    r.b = b;
    r.f = f;
    r.u = u;
    r.v = v;
    calls.push_back(r);
}

// AudioEngine.ReportBulletHit when the bullet meets the surface head on (0x73B8BE, 0x73C073).
void BulletHitAudio(const Vector3& start, const Vector3& end, const ColPoint& hit,
                    std::vector<ImpactCallRecord>& calls) {
    Vector3 dir{end.x - start.x, end.y - start.y, end.z - start.z};
    follow_camera::Normalise(dir);
    const float dot = dir.z * hit.normal.z + dir.y * hit.normal.y + dir.x * hit.normal.x;
    if (dot < 0.0f) {
        const float angle = follow_camera::ToFloat(follow_camera::Asin(-dot) * static_cast<double>(kRadToDeg));
        Add(calls, ImpactCall::BulletHitAudio, hit.surfaceB, 0, angle);
    }
}

// The entity CStats::UpdateStatsWhenWeaponHit counts (0x73B738): live, damageable, not friendly.
bool CountsAsWeaponHit(const ImpactEntity& e, const ImpactEntity& firer, const ColPoint& hit, BulletImpactWorld& world,
                       std::vector<ImpactCallRecord>& calls) {
    bool counts = false;
    if (e.type == kTypePed && e.health > 0.0f) {
        counts = true;
    } else if (e.type == kTypeVehicle && e.health > 0.0f && e.status != kStatusWrecked) {
        counts = true;
    } else if (e.type == kTypeObject && e.health > 0.0f && e.colDamageEffect != 0 && e.colDamageMultiplier >= 0.5f) {
        counts = true;
    }
    if (e.type == kTypeVehicle) {
        if (!e.canBeDamaged || (e.physicalFlags & 0x40000)) {
            counts = false;
        }
        if (IsWheel(hit.pieceB)) {
            Add(calls, ImpactCall::BurstTyre, hit.pieceB, 1, 0.0f, {}, {}, e.id);
            if (!world.burstTyre(hit.pieceB)) {
                counts = false;
            }
        }
    }
    (void)firer;
    if (e.type == kTypePed && e.sameGroupAsFirer) {
        return false;
    }
    return counts;
}

}

void DoBulletImpact(const WeaponInfo& weaponInfo, std::int32_t weaponType, const ImpactEntity& firer,
                    ImpactEntity* victim, const Vector3& start, const Vector3& end, const ColPoint& hit,
                    std::int32_t incrementalHit, BulletImpactWorld& world, std::vector<ImpactCallRecord>& calls) {
    const WeaponInfo* info = &weaponInfo;
    const bool firerIsPed = firer.type == kTypePed;
    const ImpactEntity* firedByPlayer = firerIsPed && firer.isPlayer ? &firer : nullptr;
    if (firedByPlayer) {
        Add(calls, ImpactCall::Crime, 1);
    }
    bool shake = true;
    if (!victim) {
        Add(calls, ImpactCall::Trace, 0, 0, 0.0f, start, end);
    } else {
        // 0x73B5EF: a pellet's trace starts 40% of the way to the hit.
        Vector3 traceStart = start;
        if (incrementalHit != 0) {
            const float dz = hit.point.z - start.z, dy = hit.point.y - start.y, dx = hit.point.x - start.x;
            traceStart = {dx * 0.4f + start.x, dy * 0.4f + start.y, dz * 0.4f + start.z};
        }
        Add(calls, ImpactCall::Trace, 0, 0, 0.0f, traceStart, hit.point);

        // 0x73B6BB: the stats count only the player's shots.
        if ((firedByPlayer && victim->id != firer.id) || firer.status == 0) {
            if (victim->type == kTypePed || victim->type == kTypeVehicle || victim->type == kTypeObject) {
                if (!(world.statBulletsFired < world.statBulletsThatHit)) {
                    Add(calls, ImpactCall::StatIncrement, 0x80, 0, 1.0f);
                }
            }
            if (weaponType >= 22 && weaponType <= 32 && firerIsPed) {
                const ImpactEntity& counted = firer.targeted ? *firer.targeted : *victim;
                if (CountsAsWeaponHit(counted, firer, hit, world, calls)) {
                    Add(calls, ImpactCall::WeaponHitStat, weaponType);
                }
            }
        }

        if (victim->type == kTypePed) {
            // 0x73B86A: peds of one type do not hurt each other, except civilians and players.
            std::int32_t sameAs = -1;
            if (firerIsPed) {
                sameAs = firer.id;
                if (firer.pedType == victim->pedType && firer.pedType != 4 && firer.pedType != 5 && !firer.isPlayer) {
                    return;
                }
            }
            if (victim->id == sameAs) {
                return;
            }
            bool blood = true;
            if (incrementalHit <= 0) {
                BulletHitAudio(start, end, hit, calls);
                const std::int32_t direction = world.localDirection(start.x - victim->position.x,
                                                                    start.y - victim->position.y);
                std::int32_t damage = static_cast<std::int16_t>(info->damage);
                if (incrementalHit < 0) {
                    damage = -(damage * incrementalHit);
                }
                if (firerIsPed && firer.isPlayer) {
                    // A point-blank shot that is not a shotgun's is a critical hit.
                    const Vector3 d{victim->position.x - start.x, victim->position.y - start.y,
                                    victim->position.z - start.z};
                    if (follow_camera::Magnitude(d) < 1.0f && !victim->noCriticalHits && weaponType != 25
                        && weaponType != 27) {
                        damage = 150;
                    }
                }
                Add(calls, ImpactCall::DamageEvent, damage, hit.pieceB, static_cast<float>(direction));
                blood = world.damageEvent(damage, hit.pieceB, direction);
            }
            if (firerIsPed && firer.isPlayer) {
                Add(calls, ImpactCall::Crime, 4);
            }
            if (world.blood && blood) {
                std::int32_t amount = incrementalHit != 0 ? 4 : 8;
                if (hit.pieceB == 9) {
                    amount = victim->health < 0.0f ? 32 : 16;
                }
                Add(calls, ImpactCall::Blood, amount, 0, victim->contactSurfaceBrightness);
            }
        } else {
            Add(calls, ImpactCall::Glass);
            const std::int32_t count = incrementalHit != 0 ? 2 : 8;
            const auto impactFx = [&]() {
                if (world.sphereVisible(hit.point)) {
                    Add(calls, ImpactCall::ImpactFx, hit.surfaceB, count, world.currentLighting(hit.lightingB));
                }
            };
            const Vector3 offset{hit.point.x - victim->position.x, hit.point.y - victim->position.y,
                                 hit.point.z - victim->position.z};
            if (victim->type == kTypeBuilding) {
                impactFx();
                if (firedByPlayer && firedByPlayer->hasPlayerData) {
                    Add(calls, ImpactCall::LastBuildingShot, victim->modelId);
                }
            } else if (victim->type == kTypeVehicle) {
                if (IsWheel(hit.pieceB)) {
                    Add(calls, ImpactCall::BurstTyre, hit.pieceB, 1, 0.0f, {}, {}, victim->id);
                    world.burstTyre(hit.pieceB);
                    Add(calls, ImpactCall::TyreBurstFx);
                    if (firerIsPed) {
                        if (victim->hasDriver) {
                            Add(calls, ImpactCall::VehicleEvent, -1);
                        }
                        for (std::int32_t seat = 0; seat < victim->maxPassengers && seat < 8; ++seat) {
                            if (victim->passengers[static_cast<std::size_t>(seat)]) {
                                Add(calls, ImpactCall::VehicleEvent, seat);
                            }
                        }
                    }
                } else {
                    float damage = static_cast<float>(static_cast<std::int16_t>(info->damage));
                    if (firedByPlayer && world.activeCameraMode == 0x31) {
                        damage = damage + damage;
                    }
                    Add(calls, ImpactCall::InflictDamage, 0, 0, damage);
                    impactFx();
                    float push = -10.0f;
                    if (weaponType == 24 || weaponType == 38) {
                        push = -20.0f;
                    } else if (weaponType == 25 || weaponType == 27) {
                        push = -4.0f;
                    }
                    if (world.processingLevel < 2) {
                        const float massShare = victim->mass * 0.001f;
                        const float scale = (1.0f < massShare ? 1.0f : massShare) * push;
                        Add(calls, ImpactCall::ApplyForce, 0, 0, 0.0f,
                            {hit.normal.x * scale, hit.normal.y * scale, hit.normal.z * scale}, offset);
                    }
                }
            } else if (victim->type == kTypeObject) {
                impactFx();
                if (victim->colDamageEffect >= 200) {
                    float amount = 50.0f;
                    if (victim->gunBreakMode == 1) {
                        amount = 151.0f;
                    } else if (victim->gunBreakMode == 2) {
                        amount = victim->smashMultiplier * 151.0f;
                    }
                    Add(calls, ImpactCall::ObjectDamage, 0, 0, amount);
                } else {
                    // The exe nudges a movable object and then still calls ObjectDamage(50).
                    if (!(victim->physicalFlags & 4) && victim->colDamageMultiplier < 99.9f) {
                        if (victim->isStatic && victim->uprootLimit <= 0.0f) {
                            Add(calls, ImpactCall::SetNotStatic);
                            victim->isStatic = false;
                        }
                        if (!victim->isStatic) {
                            float push = -2.0f;
                            if (victim->physicalFlags & 0xA0) {
                                push = follow_camera::Bits(0xBE4CCCCD); // -0.2
                            }
                            if (incrementalHit != 0) {
                                push = push * 0.2f;
                            }
                            Add(calls, ImpactCall::ApplyForce, 0, 0, 0.0f,
                                {hit.normal.x * push, hit.normal.y * push, hit.normal.z * push}, offset);
                        }
                    }
                    Add(calls, ImpactCall::ObjectDamage, 0, 0, 50.0f);
                }
            }
            if (incrementalHit <= 0) {
                BulletHitAudio(start, end, hit, calls);
            }
        }
    }
    // 0x73C123: the player's pad shakes with every bullet of a player.
    if (shake && firerIsPed && (firer.pedType == 0 || firer.pedType == 1)) {
        Add(calls, ImpactCall::Shake, firer.pedType, 0, 0.0f, world.focusPlayerPosition);
    }
}

}
