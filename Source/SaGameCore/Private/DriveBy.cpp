#include "DriveBy.h"

#include "FollowCameraMath.h"
#include "Weather.h"

#include <cmath>

namespace sa {
namespace {

// Constants by their bits in the executable.
constexpr float kOffsetScaleRight = follow_camera::Bits(0x3FE66666); // 0x859BB4, 1.8
constexpr float kOffsetDropRight = follow_camera::Bits(0x3DCCCCCD);  // 0x858B1C, 0.1
constexpr float kSpreadStep = follow_camera::Bits(0x3C23D70A);       // 0x858C58, 0.01
constexpr float kSpreadHalf = follow_camera::Bits(0x3FA3D70A);       // 0x872C64, 1.28
constexpr float kPlayerDistanceWeight = follow_camera::Bits(0x3E19999A); // 0x858FCC, 0.15
constexpr float kPlaneMinDistance = 5.0f;                            // 0x858C80
constexpr float kAutoAimAngleMin = 0.5f;                             // 0x858B8C
constexpr float kAutoAimDefault = 2.5f;                              // 0x858FA0
constexpr float kDegreesToRadians = follow_camera::Bits(0x3C8EFA35); // 0x8595EC
constexpr float kBlendIn = 16.0f;                                    // 0x41800000
constexpr float kBlendOut = -8.0f;                                   // 0xC1000000
constexpr float kFireBlend = follow_camera::Bits(0x3F7D70A4);        // 0x862CD0, 0.99

// RwV3dTransformPoints of one point: x·right + y·up + z·at + pos, each component in single
// precision (the hand's RwMatrix rows as right, forward, up, position).
Vector3 HandPoint(const Matrix& m, const Vector3& p) {
    return {((p.x * m.right.x + p.y * m.forward.x) + p.z * m.up.x) + m.position.x,
            ((p.x * m.right.y + p.y * m.forward.y) + p.z * m.up.y) + m.position.y,
            ((p.x * m.right.z + p.y * m.forward.z) + p.z * m.up.z) + m.position.z};
}

float Spread(std::int32_t r) {
    return static_cast<float>(r & 0xFF) * kSpreadStep - kSpreadHalf;
}

float Distance(const Vector3& a, const Vector3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt((dz * dz + dy * dy) + dx * dx);
}

}

DriveByShootingResult DoDriveByShootings(const DriveByShootingInputs& in, Weapon& weapon, const WeaponInfoTable& table,
                                         PlayerMoveAnims& anims, DriveByShootingHooks& hooks) {
    DriveByShootingResult result;
    if (!in.playerDriver || !in.canDoDriveBy || !in.pad) {
        return result;
    }
    const WeaponInfo* info = table.Get(weapon.type, 1);
    if (!info || info->slot != 4) {
        return result;
    }
    result.ran = true;
    const bool fire = in.bmx ? in.carGunFired == 1 : in.carGunFired != 0;
    const bool bike = in.rideAnimData;
    std::int32_t group = 0, left, right, front = drive_by_anim::None;
    if (!bike) {
        left = in.lowVehicle ? drive_by_anim::LowCarLeft : drive_by_anim::CarLeft;
        right = in.lowVehicle ? drive_by_anim::LowCarRight : drive_by_anim::CarRight;
    } else {
        group = in.rideAnimGroup;
        left = drive_by_anim::BikeLeft;
        right = drive_by_anim::BikeRight;
        front = drive_by_anim::BikeFront;
    }
    hooks.UpdateWeapon(weapon);
    bool lookLeft, lookRight;
    if (in.cameraMode == 1 || in.obbeCinematicCarCam || in.cameraMode == 49) {
        lookLeft = in.padLookLeft;
        lookRight = in.padLookRight;
    } else {
        lookLeft = in.camLookingLeft;
        lookRight = in.camLookingRight;
    }
    const bool aiming = bike ? fire : (lookLeft || lookRight);
    if (!aiming || static_cast<std::int32_t>(weapon.totalAmmo) < 1) {
        // 0x74216D: refill the clip from the total, fade the drive-by anims out.
        if (weapon.totalAmmo != 0) {
            const std::uint32_t clip = static_cast<std::uint32_t>(static_cast<std::int32_t>(info->ammoClip));
            weapon.ammoInClip = weapon.totalAmmo < clip ? weapon.totalAmmo : clip;
        }
        AnimAssociationState* a = anims.GetAssociation(left);
        if (a) a->blendDelta = kBlendOut;
        a = anims.GetAssociation(right);
        if (a) a->blendDelta = kBlendOut;
        if (bike) a = anims.GetAssociation(front);
        if (a) a->blendDelta = kBlendOut; // a car fades its right anim twice
        result.stopped = true;
        return result;
    }
    // Here a car looks left or right; a bike without a look direction takes its front anim.
    const std::int32_t id = lookLeft ? left : lookRight ? right : front;
    AnimAssociationState* a = anims.GetAssociation(id);
    if (!a || a->blendDelta < 0.0f) {
        a = anims.BlendAnimation(group, id, kBlendIn);
    }
    if (a) {
        if ((a->flags & anim_flag::Playing) != 0 || a->blendAmount <= kFireBlend) {
            return result;
        }
    }
    if (!fire) {
        return result;
    }
    if (weapon.timeForNextShot < in.timeInMilliseconds) {
        hooks.FireFromCar(weapon, lookLeft, lookRight);
        weapon.timeForNextShot = in.timeInMilliseconds + 70;
        hooks.GunFlash(250);
        result.fired = true;
        result.left = lookLeft;
        result.right = lookRight;
    }
    return result;
}

DriveByLine DriveByShotLine(const WeaponInfo& info, const DriveByLineInputs& in, bool left, bool right,
                            ShotWorld& world) {
    DriveByLine line;
    if (!in.driver) {
        line.ported = false; // 0x73EDE9 / 0x73EF02: a point of the col model, not reached by the driver
        return line;
    }
    Vector3 offset = info.fireOffset;
    if (!in.bike && right) {
        // 0x73F159: the hand reaches across the passenger seat.
        offset.x = offset.x * kOffsetScaleRight;
        offset.y = offset.y * kOffsetScaleRight;
        offset.z = offset.z * kOffsetScaleRight;
        offset.z = offset.z - kOffsetDropRight;
    }
    Vector3 start = HandPoint(in.rightHand, offset);
    const float sx = in.timeStep * in.moveSpeed.x;
    const float sy = in.timeStep * in.moveSpeed.y;
    const float sz = in.timeStep * in.moveSpeed.z;
    start.x = sx + start.x;
    start.y = start.y + sy;
    start.z = sz + start.z;
    const float range = info.weaponRange;
    Vector3 end;
    if (left) {
        const Vector3& r = in.vehicle.right;
        const float rx = range * r.x, ry = range * r.y, rz = range * r.z;
        end = {start.x - rx, start.y - ry, start.z - rz};
    } else {
        const Vector3& d = right ? in.vehicle.right : in.vehicle.forward;
        const float dx = range * d.x, dy = range * d.y, dz = range * d.z;
        end = {dx + start.x, dy + start.y, dz + start.z};
    }
    const std::int32_t r1 = world.Rand();
    const std::int32_t r2 = world.Rand();
    const float spreadX = Spread(r2);
    const float spreadY = Spread(r1);
    const std::int32_t r3 = world.Rand();
    end.x = spreadX + end.x;
    end.y = end.y + spreadY;
    end.z = end.z + Spread(r3);
    line.start = start;
    line.end = end;
    return line;
}

float DriveByAimRadius(const Vector3& start, const Vector3& end) {
    return Distance(end, start);
}

float PlaneGunsAutoAimAngle(std::int32_t modelIndex) {
    switch (modelIndex) {
    case 0x1A9: return 25.0f; // 0x871E00
    case 0x1BF: return 10.0f;
    case 0x1D0: return 30.0f;
    case 0x1DC: case 0x1E7: case 0x1F1: case 0x208: case 0x224: case 0x240: return 15.0f;
    case 0x234: return 20.0f;
    default: return 0.0f;
    }
}

void DoDriveByAutoAiming(bool player, const Vector3& playerPosition, std::int32_t vehicleModel, bool planeOrHeli,
                         const Vector3& vehiclePosition, std::span<const DriveByAimCandidate> candidates,
                         const Vector3& start, Vector3& end) {
    if (!player) {
        return;
    }
    float best = 10000.0f;
    std::size_t bestIndex = 0;
    const std::size_t count = candidates.size() < 16 ? candidates.size() : 16;
    for (std::size_t i = 0; i < count; ++i) {
        const DriveByAimCandidate& c = candidates[i];
        if (c.player || (c.ped && (c.dyingOrDead || c.attachedToVehicle))) {
            continue;
        }
        float score = DistToLine(start, end, c.position);
        if (planeOrHeli) {
            const float distance = Distance(c.position, vehiclePosition);
            score = score / (kPlaneMinDistance <= distance ? distance : kPlaneMinDistance);
        } else {
            score = Distance(c.position, playerPosition) * kPlayerDistanceWeight + score;
        }
        const float px = c.position.x - start.x, py = c.position.y - start.y, pz = c.position.z - start.z;
        const float ex = end.x - start.x, ey = end.y - start.y, ez = end.z - start.z;
        const float along = (ez * pz + ey * py) + ex * px;
        if (along > 0.0f && score < best) {
            best = score;
            bestIndex = i;
        }
    }
    const float angle = PlaneGunsAutoAimAngle(vehicleModel);
    // fptan of the angle in radians (the product rounded to single, the tangent not).
    const double threshold = angle <= kAutoAimAngleMin ? static_cast<double>(kAutoAimDefault)
                                                        : std::tan(static_cast<double>(angle * kDegreesToRadians));
    if (!(static_cast<double>(best) < threshold)) {
        return;
    }
    const Vector3& p = candidates[bestIndex].position;
    const float ratio = Distance(start, end) / Distance(start, p);
    const float dx = (p.x - start.x) * ratio;
    const float dy = (p.y - start.y) * ratio;
    const float dz = (p.z - start.z) * ratio;
    end = {dx + start.x, dy + start.y, dz + start.z};
}

}
