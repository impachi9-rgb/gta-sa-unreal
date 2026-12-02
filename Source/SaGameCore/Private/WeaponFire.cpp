#include "WeaponFire.h"

#include "FollowCameraMath.h"

#include <cmath>
#include <cstdint>

namespace sa {
namespace {

using follow_camera::Cross;
using follow_camera::Magnitude;
using follow_camera::Normalise;

Vector3 Sub(const Vector3& a, const Vector3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

// Constants by their bits in the executable (the decimal forms a disassembler prints round them).
constexpr float kDegreesToRadians = follow_camera::Bits(0x3C8EFA35); // 0x8595EC, pi / 180
constexpr float kSwayRate = follow_camera::Bits(0x3BCDE32E);         // 0x8D6118, pi / 500
constexpr float kRandScale = follow_camera::Bits(0x38000100);        // 0x858C7C, 1 / 32767
constexpr float kTargetSpeedScale = follow_camera::Bits(0x3F68BA2F); // 0x872C70, 10 / 11

// round24(time * c) for the fild/fmul pair: time is exact on the x87 stack, the product is
// rounded once to single precision (precision control 24 bits). A time with the top bit set is
// first made unsigned by adding 2^32, which rounds as well.
float TimeTimes(std::uint32_t time, float c) {
    if (time >= 0x80000000u) {
        const float t = static_cast<float>(static_cast<double>(time));
        return t * c;
    }
    const double a = static_cast<double>(time), b = static_cast<double>(c);
    const double hi = a * b;
    const double lo = std::fma(a, b, -hi); // the exact product is hi + lo
    float f = static_cast<float>(hi);
    const double fd = static_cast<double>(f);
    // Rounding hi again is wrong only when hi lies exactly halfway between two floats: the
    // exact product is then on the side lo points to.
    if (hi != fd && lo != 0.0) {
        const float g = std::nextafter(f, hi > fd ? INFINITY : -INFINITY);
        if (std::fabs(hi - fd) == std::fabs(static_cast<double>(g) - hi)) {
            f = lo > 0.0 ? std::fmax(f, g) : std::fmin(f, g);
        }
    }
    return f;
}

// The sway the player's shots get: A·f·sin(t) then B·f·cos(t), t = time × 0.00628319.
void Sway(Vector3& target, const Vector3& a, const Vector3& b, float f, std::uint32_t time) {
    const float t = TimeTimes(time, kSwayRate);
    const float s = static_cast<float>(std::sin(static_cast<double>(t)));
    const float c = static_cast<float>(std::cos(static_cast<double>(t)));
    const float az = a.z * f, ay = a.y * f, ax = a.x * f;
    target.x = ax * s + target.x;
    target.y = target.y + ay * s;
    const float z = az * s + target.z;
    const float bz = b.z * f, by = b.y * f, bx = b.x * f;
    target.x = bx * c + target.x;
    target.y = target.y + by * c;
    target.z = bz * c + z;
}

// The axes of the sway: across the camera (cams[0] front × up) and its up vector in the aim
// camera modes 53 and 55, else across and over the target point's own position vector.
void SwayAxes(const ShotCamera& camera, const Vector3& target, Vector3& a, Vector3& b) {
    if (camera.cam0Mode == 0x35 || camera.cam0Mode == 0x37) {
        a = Cross(camera.cam0Front, camera.cam0Up);
        Normalise(a);
        b = camera.cam0Up;
    } else {
        a = Cross(target, {0.0f, 0.0f, 1.0f});
        Normalise(a);
        b = Cross(a, target);
        Normalise(b);
    }
}

// pIgnoreEntity for the aimed shots (0x7402EE): the ped's vehicle or the vehicle it is attached
// to unless their byte +0x42D bit 2 is set; otherwise it is left as it was.
std::int32_t AimedIgnore(const ShotShooter& s) {
    if (s.inVehicle && s.vehicle >= 0 && !s.vehicleNoIgnore) { return s.vehicle; }
    if (s.attachedTo >= 0 && s.attachedIsVehicle && !s.attachedNoIgnore) { return s.attachedTo; }
    return -2;
}

}

void Find3rdPersonCamTargetVector(const ShotCamera& camera, float range, const Vector3& muzzle, Vector3& source,
                                  Vector3& target) {
    const float halfFov = camera.activeFov * 0.5f;
    const float radians = halfFov * kDegreesToRadians;
    const double tangent = std::tan(static_cast<double>(radians)); // fptan, not rounded
    const float across = follow_camera::ToFloat(static_cast<double>((camera.crosshairMultX - 0.5f) +
                                                                    (camera.crosshairMultX - 0.5f)) * tangent);
    const float down = 0.5f - camera.crosshairMultY;
    const float scale = (1.0f / camera.aspectRatio) * (down + down);
    const float vertical = follow_camera::ToFloat(static_cast<double>(scale) * tangent);
    source = camera.activeSource;
    Vector3 dir = camera.activeFront;
    dir.x = vertical * camera.activeUp.x + dir.x;
    dir.y = vertical * camera.activeUp.y + dir.y;
    dir.z = vertical * camera.activeUp.z + dir.z;
    const Vector3 right = Cross(camera.activeFront, camera.activeUp);
    dir.x = across * right.x + dir.x;
    dir.y = across * right.y + dir.y;
    dir.z = across * right.z + dir.z;
    Normalise(dir);
    const Vector3 d = Sub(muzzle, source);
    const float along = (d.x * dir.x + d.z * dir.z) + d.y * dir.y;
    source.x = along * dir.x + source.x;
    source.y = along * dir.y + source.y;
    source.z = along * dir.z + source.z;
    target = {source.x + range * dir.x, source.y + range * dir.y, source.z + range * dir.z};
}

float TargetWeaponRangeMultiplier(const ShotEntity* target, bool ownerIsPed, bool ownerIsPlayer, std::int16_t camMode) {
    // A null target pointer in the exe; the host's ids of peds are negative (the player's is -2),
    // so only -1 means none (bug 319).
    if (!target || target->id == -1) { return 1.0f; }
    if (target->kind == ShotEntityKind::Vehicle && !target->isBike) { return 3.0f; }
    if (target->kind == ShotEntityKind::Ped && (target->pedInCarNotBike || target->pedAttachedToCarNotBike)) { return 3.0f; }
    if (!ownerIsPed || !ownerIsPlayer) { return 1.0f; }
    if (camMode == 0x31) { return 2.0f; }
    if (camMode == 0x2D) { return 3.0f; }
    return 1.0f;
}

InstantHitResult FireInstantHit(const WeaponInfo& info, std::int32_t weaponType, const ShotShooter& shooter,
                                float recoil, const Vector3& origin, const Vector3& muzzle,
                                const ShotEntity* targetEntity, const Vector3* target, bool gunPointedArg,
                                const ShotCamera& camera, std::uint32_t timeInMilliseconds, ShotWorld& world) {
    InstantHitResult r;
    r.recoil = recoil;
    Vector3 o = origin;
    Vector3 t{};
    float f = 0.0f;
    // targetEntity != nullptr; -1 is the host's "none", any other id an entity (bug 319: the
    // player's ped, -2, read as none sent a script ped's drive-by along its own forward vector).
    const bool hasTarget = targetEntity && targetEntity->id != -1;
    // The accuracy factor (0x73FBFD): (100 − m_nWeaponAccuracy) / accuracy, halved when a
    // player ducks.
    {
        volatile float v = 100.0f - static_cast<float>(shooter.weaponAccuracy);
        v = v / info.accuracy;
        f = v;
        if (shooter.hasPlayerData && shooter.ducking) { f = f * 0.5f; }
    }
    if (weaponType == weapon::Shotgun || weaponType == weapon::Sawnoff || weaponType == weapon::Spas12) {
        f = 0.0f;
        r.shotgunSpreadSet = true;
        r.shotgunSpread = 0.05f / info.accuracy;
    }
    ShotEntity hit;
    std::int32_t ignore = -2;
    bool lineTest = false;
    Vector3 lineStart{};
    if (shooter.useGunSkipAim) {
        // Along ped node 6's bone: (range, 0, 0) through its matrix (RwV3dTransformPoints).
        const Matrix& m = shooter.skipAimBone;
        const float x = info.weaponRange;
        t = {x * m.right.x + 0.0f * m.forward.x + 0.0f * m.up.x + m.position.x,
             x * m.right.y + 0.0f * m.forward.y + 0.0f * m.up.y + m.position.y,
             x * m.right.z + 0.0f * m.forward.z + 0.0f * m.up.z + m.position.z};
        if (shooter.inVehicle && shooter.vehicle >= 0) { ignore = shooter.vehicle; }
        else if (shooter.attachedTo >= 0 && shooter.attachedIsVehicle) { ignore = shooter.attachedTo; }
        lineStart = o;
        lineTest = true;
    } else if (hasTarget || target) {
        // An entity or point to shoot at: AI peds and the player's lock-on.
        if (!shooter.gunPointedSuccessfully && !gunPointedArg) {
            // No line test: the events and DoBulletImpact still run, towards (0, 0, 0).
            r.silenced = weaponType == weapon::PistolSilenced || weaponType == weapon::Teargas;
            r.shotStart = origin;
            r.impactStart = muzzle;
            r.impactEnd = t;
            return r;
        }
        if (!target) {
            t = targetEntity->kind == ShotEntityKind::Ped ? targetEntity->aimPoint : targetEntity->position;
        } else {
            t = *target;
        }
        Vector3 d = Sub(t, o);
        const float squared = d.x * d.x + d.y * d.y + d.z * d.z;
        const float length = std::sqrt(squared) < 0.01f ? 0.01f : std::sqrt(squared);
        const float inverse = 1.0f / length;
        d = {inverse * d.x, inverse * d.y, inverse * d.z};
        const float range = TargetWeaponRangeMultiplier(targetEntity, true, shooter.IsPlayer(), camera.activeMode) *
                            info.weaponRange;
        t = {range * d.x + o.x, range * d.y + o.y, o.z + range * d.z};
        if (shooter.hasPlayerData && f != 0.0f) {
            const float fivePerRange = 5.0f / info.weaponRange;
            const float factor = 1.0f < fivePerRange ? 1.0f : 5.0f / info.weaponRange;
            float f2 = factor * f;
            f2 = f2 * recoil;
            f2 = f2 * 0.75f;
            const float half = f2 * 0.5f;
            const float low = 0.2f < half ? 0.2f : half;
            // CGeneral::GetRandomNumberInRange(low, f2).
            const float random = static_cast<float>(world.Rand()) * kRandScale;
            f2 = random * (f2 - low) + low;
            Vector3 a, b;
            SwayAxes(camera, t, a, b);
            Sway(t, a, b, f2, timeInMilliseconds);
            r.recoil = static_cast<float>(static_cast<std::int16_t>(info.damage)) * 0.04f + r.recoil;
            r.recoilChanged = true;
        } else if (f > 0.0f) {
            if (hasTarget && targetEntity->kind == ShotEntityKind::Ped && targetEntity->isPlayerPed) {
                const float speed = Magnitude(targetEntity->moveSpeed);
                const float limited = speed > 0.33f ? 0.33f : speed;
                f = (limited * kTargetSpeedScale + 0.8f) * f;
            }
            const float r1 = static_cast<float>(world.Rand()) * kRandScale;
            const float r2 = static_cast<float>(world.Rand()) * kRandScale;
            const float r3 = static_cast<float>(world.Rand()) * kRandScale;
            const float dz = (r1 * 0.2f - 0.1f) * f;
            t.x = (r3 * 0.4f - 0.2f) * f + t.x;
            t.y = t.y + (r2 * 0.4f - 0.2f) * f;
            t.z = dz + t.z;
        }
        ignore = AimedIgnore(shooter);
        r.includeBikers = shooter.IsPlayer();
        lineStart = o;
        lineTest = true;
    } else if (shooter.IsPlayer() && (camera.activeMode == 0x35 || camera.activeMode == 0x37 ||
                                      camera.activeMode == 0x41)) {
        // The player's free aim: the camera's crosshair line at three times the range.
        Vector3 source;
        Find3rdPersonCamTargetVector(camera, info.weaponRange * 3.0f, o, source, t);
        if (f != 0.0f) {
            const float fivePerRange = 5.0f / info.weaponRange * 3.0f;
            const float factor = 1.0f < fivePerRange ? 1.0f : 5.0f / info.weaponRange * 3.0f;
            float f2 = factor * f;
            f2 = f2 * recoil;
            f2 = f2 * 0.75f;
            Vector3 a, b;
            SwayAxes(camera, t, a, b);
            Sway(t, a, b, f2, timeInMilliseconds);
            r.recoil = static_cast<float>(static_cast<std::int16_t>(info.damage)) * 0.04f + r.recoil;
            r.recoilChanged = true;
        }
        if (shooter.inVehicle && shooter.vehicle >= 0 && !shooter.vehicleNoIgnore) {
            ignore = shooter.vehicle;
        } else if (shooter.attachedTo >= 0 && shooter.attachedIsVehicle) {
            ignore = shooter.attachedNoIgnore ? shooter.id : shooter.attachedTo;
        } else {
            ignore = shooter.id;
        }
        r.includeBikers = r.includeCarTyres = true;
        r.lineTested = true;
        r.lineStart = source;
        r.lineEnd = t;
        r.ignoreEntity = ignore;
        if (world.ProcessLineOfSight(source, t, r.point, hit, ignore, true, true)) {
            // The range cut measures the horizontal distance only (0x740735).
            const Vector3 d = Sub(r.point.point, source);
            const float distance = std::sqrt(d.y * d.y + d.x * d.x);
            const float reach = TargetWeaponRangeMultiplier(&hit, true, true, camera.activeMode) * info.weaponRange;
            if (reach < distance) {
                hit = ShotEntity{};
            } else if (hit.id != -1) { // any entity: the host's ids are negative for peds
                r.occupantCheck = true; // CheckForShootingVehicleOccupant (0x73F480)
            }
        } else {
            hit = ShotEntity{};
        }
    } else {
        // Along the ped's forward vector, range long; AI peds with bDoomAim correct the height.
        t = {info.weaponRange * shooter.forward.x + muzzle.x, info.weaponRange * shooter.forward.y + muzzle.y,
             info.weaponRange * shooter.forward.z + muzzle.z};
        if (shooter.doomAim && !(shooter.IsPlayer() && info.Has(weapon_flag::CanAim))) { world.DoDoomAiming(o, t); }
        if (shooter.inVehicle && shooter.vehicle >= 0) {
            ignore = shooter.vehicle;
        } else if (shooter.attachedTo >= 0 && shooter.attachedIsVehicle) {
            ignore = shooter.attachedTo;
        } else {
            ignore = shooter.id;
        }
        lineStart = o;
        lineTest = true;
    }
    if (lineTest) {
        r.lineTested = true;
        r.lineStart = lineStart;
        r.lineEnd = t;
        r.ignoreEntity = ignore;
        if (!world.ProcessLineOfSight(lineStart, t, r.point, hit, ignore, r.includeBikers, false)) { hit = ShotEntity{}; }
    }
    r.hit = hit;
    r.silenced = weaponType == weapon::PistolSilenced || weaponType == weapon::Teargas;
    r.shotStart = o;
    r.shotEnd = t;
    r.impactStart = muzzle;
    r.impactEnd = t;
    return r;
}

float WeaponRadiusOnScreen(const WeaponInfo& info, std::int32_t weaponType, float recoil, bool ducking) {
    float radius = 0.5f / info.accuracy;
    if (info.fire == WeaponFire::Melee) {
        return 0.0f;
    }
    if (weaponType == 25 || weaponType == 26 || weaponType == 27) {
        radius = radius * 1.0f;
    } else {
        // Shorter-range weapons draw a wider circle; the recoil widens it, ducking halves it.
        float range = 15.0f / info.weaponRange;
        if (1.0f < range) {
            range = 1.0f;
        }
        const float spread = 0.5f * recoil + 1.0f;
        radius = spread * (range * radius);
        if (ducking) {
            radius = radius * 0.5f;
        }
    }
    if (radius < 0.2f) {
        radius = 0.2f;
    }
    return radius;
}

}
