#include "GangDriveBy.h"

#include "FollowCameraMath.h"

#include <cmath>
#include <cstdint>

// CTaskSimpleGangDriveBy as read from gta_sa.exe 1.0 US. The game runs the x87 with the
// precision control at 24 bits: every add, subtract, multiply, divide and square root rounds to
// float precision; fpatan / fsin / fcos are not rounded until the next operation (double
// here). Comparisons follow the FCOM flag tests of the instructions (Fcom below), so a NaN
// takes the same branch as in the exe.
namespace sa {
namespace {

using follow_camera::Normalise;
namespace gd = gang_drive_by;

constexpr float kPi = follow_camera::Bits(0x40490FDB);        // 0x858CB8
constexpr float kMinusPi = follow_camera::Bits(0xC0490FDB);   // 0x858CC0
constexpr float kTwoPi = follow_camera::Bits(0x40C90FDB);     // 0x858CBC
constexpr float kHalfPi = follow_camera::Bits(0x3FC90FDB);    // 0x858FE4
constexpr float kQuarterPi = 0.7853981852531433f;             // 0x859AB0
constexpr float kMinusQuarterPi = -0.7853981852531433f;       // 0x86DAF8
constexpr float kThreeQuarterPi = 2.356194496154785f;         // 0x86DAF4
constexpr float kMinusThreeQuarterPi = -2.356194496154785f;   // 0x86DAF0
constexpr float kTwoOverPi = 0.6366197466850281f;             // 0x858FB8
constexpr float kFireTime = 0.30000001192092896f;             // 0x8D2E84 the shot's frame
constexpr float kLoopStart = 0.26669999957084656f;            // 0x8D2E7C
constexpr float kLoopEnd = 0.4332999885082245f;               // 0x8D2E80

// The FPU status flags after FCOM a, b: C0 below or unordered, C2 unordered, C3 equal or
// unordered. The tests the exe makes on them by name.
struct Fcom {
    bool c0, c2, c3;
};
Fcom Compare(double a, double b) {
    const bool unordered = std::isnan(a) || std::isnan(b);
    return {unordered || a < b, unordered, unordered || a == b};
}
// TEST AH,0x41; JZ: a > b.
bool Above(double a, double b) {
    const Fcom f = Compare(a, b);
    return !f.c0 && !f.c3;
}
// TEST AH,0x05; JP not taken (odd parity): a < b, NaN excluded.
bool Below(double a, double b) {
    const Fcom f = Compare(a, b);
    return f.c0 != f.c2;
}
// TEST AH,0x41; JP not taken (odd parity): a <= b, NaN excluded.
bool BelowOrEqual(double a, double b) {
    const Fcom f = Compare(a, b);
    return f.c0 != f.c3;
}
// TEST AH,0x01 clear: a >= b, NaN excluded.
bool NotBelow(double a, double b) { return !Compare(a, b).c0; }

// CGeneral::GetRandomNumberInRange(int, int) (0x407180).
std::int32_t RandomInRange(GangDriveByHooks& hooks, std::int32_t low, std::int32_t high) {
    const float roll = static_cast<float>(hooks.Rand()) * 3.0517578e-05f; // 1 / 32768
    return static_cast<std::int32_t>(roll * static_cast<float>(high - low)) + low;
}

// CPlaceable::GetHeading of the vehicle: atan2(-forward.x, forward.y) with a matrix (fpatan,
// unrounded), the placement's heading without.
double VehicleHeading(const GangDriveByPed& ped) {
    if (!ped.vehicleHasMatrix) {
        return ped.vehicleHeading;
    }
    return std::atan2(-static_cast<double>(ped.vehicleMatrix.forward.x),
                      static_cast<double>(ped.vehicleMatrix.forward.y));
}

// The target point: TransformPoint(target matrix, coords) with a target, coords without.
Vector3 TargetPoint(const GangDriveByTask& task, const GangDriveByPed& ped) {
    if (task.target >= 0 && ped.target.present) {
        return TransformPoint(ped.target.matrix, task.coords);
    }
    return task.coords;
}

bool CoordsZero(const GangDriveByTask& task) {
    return task.coords.x == 0.f && task.coords.y == 0.f && task.coords.z == 0.f;
}

// The required anim of a direction (0 forward, 1 left, 2 back, 3 right) for the seat.
std::int32_t DirectionAnim(std::int32_t direction, bool seatRhs) {
    switch (direction) {
    case 0: return seatRhs ? gd::RhsFwd : gd::LhsFwd;
    case 1: return seatRhs ? gd::TopRhs : gd::Lhs;
    case 2: return seatRhs ? gd::RhsBwd : gd::LhsBwd;
    case 3: return seatRhs ? gd::Rhs : gd::TopLhs;
    default: return gd::NoAnim;
    }
}

// The camera's range for the player's aim: Cams[ActiveCam] in MODE_TWOPLAYER_IN_CAR_AND_SHOOTING
// (49) aims from the camera's distance plus 20, MODE_AIMWEAPON_FROMCAR (55) 20; any other mode
// returns false (no aim, no shot).
bool PlayerAimRange(const GangDriveByPed& ped, float& range) {
    range = 20.f; // 0x41A00000
    if (ped.camera.activeMode == 0x31) {
        const float dx = ped.position.x - ped.camera.activeSource.x;
        const float dy = ped.position.y - ped.camera.activeSource.y;
        const float dz = ped.position.z - ped.camera.activeSource.z;
        range = std::sqrt(dx * dx + dy * dy + dz * dz) + 20.f; // 0x858BA4
        return true;
    }
    return ped.camera.activeMode == 0x37;
}

}

GangDriveByTask MakeGangDriveBy(std::int32_t target, const Vector3* targetPos, float abortRange, std::int8_t frequency,
                                DriveByStyle style, bool seatRhs) {
    GangDriveByTask task;
    task.target = target;
    task.coords = targetPos ? *targetPos : Vector3{};
    task.abortRange = abortRange;
    task.frequency = frequency;
    task.style = style;
    task.seatRhs = seatRhs;
    return task;
}

bool CanPedLeanOut(std::int32_t handlingAnimGroup, std::int32_t vehicleSubType, bool driverOrFrontPassenger) {
    const std::int32_t group = handlingAnimGroup + 0x58;
    if (group == 0x65) {
        return driverOrFrontPassenger;
    }
    if (group >= 0x66 && group <= 0x6A) {
        return false;
    }
    return vehicleSubType != 3 && vehicleSubType != 4 && vehicleSubType != 6 && vehicleSubType != 5;
}

std::int32_t GangDriveByStepMs(float timeStep) {
    const float ms = (timeStep * 0.02f) * 1000.f; // 0x858B38, 0x858C4C
    return static_cast<std::int32_t>(ms);         // __ftol truncates
}

// 0x621960
void SetupStaticAnimForPlayer(GangDriveByTask& task, const GangDriveByPed& ped, GangDriveByHooks& hooks) {
    const std::int16_t mode = ped.camera.activeMode;
    if (mode != 0x37 && mode != 0x31) {
        task.inRangeToShoot = false;
        task.inWeaponRange = true;
    } else {
        task.inRangeToShoot = true;
        task.inWeaponRange = true;
        // Cams[ActiveCam].Front; MODE_TWOPLAYER_IN_CAR_AND_SHOOTING takes Get_TwoPlayer_AimVector
        // (not ported: the two-player game is not).
        const Vector3 front = ped.camera.activeFront;
        double angle = std::atan2(-static_cast<double>(front.x), static_cast<double>(front.y)) - VehicleHeading(ped);
        angle = static_cast<float>(angle); // FSUBP under the 24-bit precision control
        if (Above(angle, kPi)) {
            angle = static_cast<float>(angle - kTwoPi);
        } else if (Below(angle, kMinusPi)) {
            angle = static_cast<float>(angle + kTwoPi);
        }
        angle = static_cast<float>(angle + kQuarterPi);
        if (Below(angle, 0.0)) {
            angle = static_cast<float>(angle + kTwoPi);
        }
        const float scaled = static_cast<float>(angle * kTwoOverPi);
        const auto direction = static_cast<std::int8_t>(static_cast<std::int32_t>(scaled));
        const std::int32_t anim = DirectionAnim(direction, task.seatRhs);
        if (anim != gd::NoAnim) {
            task.requiredAnimId = anim;
        }
    }
    if (!ped.coopGame) {
        hooks.SetPlayerWeaponCameraMode();
    }
    if (ped.player) {
        hooks.SetFreeAiming(); // m_pPlayerData, which only players have
    }
    if (ped.player) {
        hooks.SetCanDoDriveBy(false);
    }
}

// 0x621B10
bool CheckIfThereNoObstaclesForFiring(GangDriveByTask& task, const GangDriveByPed& ped, const Vector3& point,
                                      GangDriveByHooks& hooks) {
    if (ped.timeInMilliseconds > task.losCheckTime) {
        task.losBlocked = false;
        if (task.target >= 0) {
            const Vector3 from{ped.position.x, ped.position.y, ped.position.z + 0.5f}; // 0x858B8C
            if (!hooks.LineOfSightClear(from, point)) {
                task.losBlocked = true;
            }
        }
        const float roll = static_cast<float>(hooks.Rand() & 0xFFFF) * 3.0517578e-05f; // 0x858B14
        const auto delay = static_cast<std::int32_t>(roll * -500.f);                   // 0x85AB78
        task.losCheckTime = ped.timeInMilliseconds - static_cast<std::uint32_t>(delay) + 1750u;
    }
    return !task.losBlocked;
}

// 0x627600
void SetupStaticAnimForNPC(GangDriveByTask& task, const GangDriveByPed& ped, const WeaponInfo& info,
                           GangDriveByHooks& hooks) {
    const float range = info.weaponRange;
    Vector3 d;
    if (task.target >= 0 && ped.target.present) {
        const Vector3 p = TransformPoint(ped.target.matrix, task.coords);
        d = {p.x - ped.position.x, p.y - ped.position.y, p.z - ped.position.z};
    } else {
        d = {task.coords.x - ped.position.x, task.coords.y - ped.position.y, task.coords.z - ped.position.z};
    }
    const float distance = std::sqrt((d.z * d.z + d.x * d.x) + d.y * d.y);
    const double toTarget = std::atan2(-static_cast<double>(d.x), static_cast<double>(d.y));
    float angle = static_cast<float>(toTarget - VehicleHeading(ped));
    if (Above(angle, kPi)) {
        angle = angle - kTwoPi;
    } else if (Below(angle, kMinusPi)) {
        angle = angle + kTwoPi;
    }
    task.inRangeToShoot = false;
    task.inWeaponRange = Below(distance, range);
    if (!task.reachedAbortRange) {
        if (Below(distance, task.abortRange)) {
            task.reachedAbortRange = true;
        }
    } else if (Above(distance, task.abortRange)) {
        task.nextCommand = gd::CmdStop;
        return;
    }
    if (task.target >= 0 && ped.target.present) {
        if (ped.target.kind == ShotEntityKind::Ped && BelowOrEqual(ped.target.health, 0.0)) {
            task.nextCommand = gd::CmdStop;
            return;
        }
        if (ped.target.kind == ShotEntityKind::Vehicle && BelowOrEqual(ped.target.health, 0.0)) {
            task.nextCommand = gd::CmdStop;
            return;
        }
    }
    const Vector3 point{d.x + ped.position.x, d.y + ped.position.y, d.z + ped.position.z};
    if (!CheckIfThereNoObstaclesForFiring(task, ped, point, hooks)) {
        task.inRangeToShoot = false;
        return;
    }
    const DriveByStyle style = task.style;
    std::int8_t direction = -1;  // DL: the quadrant of the target
    std::int8_t side = 0;        // -1 left, 1 right
    std::int8_t frontBack = 0;   // -1 front; 1 is never set (the exe tests > 1.83 && < -1.83)
    if (style != DriveByStyle::FixedLhs && style != DriveByStyle::FixedRhs && style != DriveByStyle::FixedFwd &&
        style != DriveByStyle::FixedBak) {
        float shifted = angle + kQuarterPi;
        if (Below(shifted, 0.0)) {
            shifted = shifted + kTwoPi;
        }
        direction = static_cast<std::int8_t>(static_cast<std::int32_t>(shifted * kTwoOverPi));
        if (Above(angle, 0.2617993950843811f) && Below(angle, 2.879793405532837f)) {
            side = -1;
        } else if (Below(angle, -0.2617993950843811f) && Above(angle, -2.879793405532837f)) {
            side = 1;
        }
        if (Below(angle, 1.3089969158172607f) && Above(angle, -1.3089969158172607f)) {
            frontBack = -1;
        } else if (Above(angle, 1.8325958251953125f) && Below(angle, -1.8325958251953125f)) {
            frontBack = 1;
        }
    }
    const bool noAnim = task.requiredAnimId == gd::NoAnim;
    const auto fromDirection = [&](std::int8_t a, std::int8_t b) -> std::int8_t {
        if (direction == a) return a;
        if (direction == b) return b;
        return -1;
    };
    std::int8_t pick = -1;
    switch (style) {
    case DriveByStyle::FixedLhs: pick = 1; break;
    case DriveByStyle::FixedRhs: pick = 3; break;
    case DriveByStyle::StartFromLhs: pick = noAnim ? 1 : fromDirection(1, 3); break;
    case DriveByStyle::StartFromRhs: pick = noAnim ? 3 : fromDirection(1, 3); break;
    case DriveByStyle::AiSide:
        pick = noAnim ? (side == -1 ? 1 : side == 1 ? 3 : -1) : fromDirection(1, 3);
        break;
    case DriveByStyle::FixedFwd: pick = 0; break;
    case DriveByStyle::FixedBak: pick = 2; break;
    case DriveByStyle::AiFwdBak:
        pick = noAnim ? (frontBack == -1 ? 0 : frontBack == 1 ? 2 : -1) : fromDirection(0, 2);
        break;
    case DriveByStyle::AiAllDirn: pick = direction; break;
    default: break;
    }
    if (pick < 0 || pick > 3) {
        return;
    }
    task.requiredAnimId = DirectionAnim(pick, task.seatRhs);
    if (!Below(distance, range)) {
        return;
    }
    bool inRange = false;
    switch (pick) {
    case 0: inRange = NotBelow(angle, kMinusQuarterPi) && BelowOrEqual(angle, kQuarterPi); break;
    case 1: inRange = NotBelow(angle, kQuarterPi) && BelowOrEqual(angle, kThreeQuarterPi); break;
    case 2: inRange = NotBelow(angle, kMinusThreeQuarterPi) || BelowOrEqual(angle, kThreeQuarterPi); break;
    case 3: inRange = NotBelow(angle, kMinusThreeQuarterPi) && BelowOrEqual(angle, kMinusQuarterPi); break;
    default: break;
    }
    if (inRange) {
        task.inRangeToShoot = true;
    }
}

// 0x627B20
bool GangDriveByBlendAnimation(GangDriveByTask& task, const GangDriveByPed& ped, const WeaponInfo& info,
                               GangDriveByHooks& hooks) {
    if (!hooks.AnimBlockLoaded(task.requiredAnimGroup)) {
        hooks.RequestAnimBlock(task.requiredAnimGroup);
        return false;
    }
    if (!task.animsReferenced) {
        hooks.AddAnimBlockRef(task.requiredAnimGroup);
        task.animsReferenced = true;
    }
    AnimAssociationState* old = task.assocAnimId >= 0 ? hooks.FindAssociation(task.assocAnimId) : nullptr;
    if (!old) {
        task.assocAnimId = -1;
    }
    if (task.requiredAnimId == gd::NoAnim && !old) {
        return false;
    }
    bool blend = false;
    if (!old) {
        blend = task.attackTimer < 1 && task.inWeaponRange;
    } else if (task.assocAnimId != task.requiredAnimId) {
        const std::int8_t next = task.nextCommand;
        blend = (next == gd::CmdAim || next == gd::CmdFire || next == gd::CmdBurst) && task.lastCommand < 4;
    }
    if (blend) {
        if (old) {
            // SetDeleteCallback(CDefaultAnimCallback::DefaultAnimCB): the old one no longer
            // clears the task's pointer; it stops playing and fades out under the new one.
            old->flags = static_cast<std::uint16_t>(old->flags & ~gd::AnimPlaying);
        }
        AnimAssociationState* added = hooks.BlendAnimation(task.requiredAnimGroup, task.requiredAnimId, 4.0f);
        task.assocAnimId = added ? task.requiredAnimId : -1;
        if (task.nextCommand == gd::CmdBurst && task.burstShots < 2) {
            task.burstShots = static_cast<std::int8_t>(
                RandomInRange(hooks, 2, static_cast<std::int16_t>(info.ammoClip)));
        }
        if (!old) {
            task.lastCommand = task.nextCommand;
            task.nextCommand = gd::CmdNone;
        } else {
            if (added) {
                hooks.SetCurrentTime(*added, kLoopStart);
                added->flags = static_cast<std::uint16_t>(added->flags & ~gd::AnimPlaying);
            }
            task.lastCommand = gd::CmdAim;
            task.nextCommand = gd::CmdNone;
            if (!ped.player) {
                task.attackTimer = 100;
            }
        }
        old = added;
    }
    if (!old) {
        return false;
    }
    return Above(old->blendAmount, 0.8999999761581421) && NotBelow(old->blendDelta, 0.0); // 0x858C20
}

// 0x627CC0
GangDriveByShot GangDriveByFireGun(const GangDriveByTask& task, const GangDriveByPed& ped, const WeaponInfo& info,
                                   GangDriveByHooks& hooks) {
    GangDriveByShot shot;
    const Vector3 muzzle = hooks.RightHandPoint(info.fireOffset);
    shot.muzzle = muzzle;
    const Vector3& vp = ped.vehicleMatrix.position;
    const Vector3 rel{muzzle.x - vp.x, muzzle.y - vp.y, muzzle.z - vp.z};
    Vector3 dir;
    if (!ped.player) {
        const Vector3 p = TargetPoint(task, ped);
        dir = {p.x - muzzle.x, p.y - muzzle.y, p.z - muzzle.z};
    } else {
        float range = 0.f;
        if (!PlayerAimRange(ped, range)) {
            return shot;
        }
        Vector3 source, target;
        Find3rdPersonCamTargetVector(ped.camera, range, muzzle, source, target);
        dir = {target.x - muzzle.x, target.y - muzzle.y, target.z - muzzle.z};
        hooks.ResetAttackButtonCounter();
    }
    Normalise(dir);
    shot.direction = dir;
    const Matrix& m = ped.vehicleMatrix;
    const std::int32_t anim = task.assocAnimId >= 0 && hooks.FindAssociation(task.assocAnimId) ? task.assocAnimId : -1;
    const auto along = [&](const Vector3& axis) { return (dir.z * axis.z + dir.y * axis.y) + dir.x * axis.x; };
    const auto relAlong = [&](const Vector3& axis) { return (rel.y * axis.y + rel.z * axis.z) + rel.x * axis.x; };
    const auto exitAt = [&](float t) {
        return Vector3{dir.x * t + muzzle.x, dir.y * t + muzzle.y, dir.z * t + muzzle.z};
    };
    Vector3 origin = muzzle;
    if (anim == gd::Lhs || anim == gd::TopRhs || task.fakeShootDirn == 1) {
        const float d = -along(m.right);
        if (Above(d, 0.10000000149011612)) {
            origin = exitAt(((ped.boundMin.x - relAlong(m.right)) - 0.2f) / d);
        }
    } else if (anim == gd::Rhs || anim == gd::TopLhs || task.fakeShootDirn == 3) {
        const float d = along(m.right);
        if (Above(d, 0.10000000149011612)) {
            origin = exitAt(((ped.boundMax.x - relAlong(m.right)) + 0.2f) / d);
        }
    } else if (anim == gd::LhsBwd || anim == gd::RhsBwd || task.fakeShootDirn == 2) {
        const float d = -along(m.forward);
        if (Above(d, 0.10000000149011612)) {
            origin = exitAt(((ped.boundMin.y - relAlong(m.forward)) - 0.2f) / d);
        }
    } else {
        const float d = along(m.forward);
        if (Above(d, 0.10000000149011612)) {
            origin = exitAt(((ped.boundMax.y - relAlong(m.forward)) + 0.2f) / d);
        }
    }
    shot.origin = origin;
    hooks.PedIkFlags(0, 1);
    if (!CoordsZero(task)) {
        shot.hasTargetPos = true;
        shot.targetPos = TargetPoint(task, ped);
    }
    hooks.Fire(muzzle, origin, task.target, shot.hasTargetPos ? &shot.targetPos : nullptr);
    hooks.GunFlash(250); // 0x8D2E90
    shot.fired = true;
    return shot;
}

// 0x628350
GangDriveByAim GangDriveByProcessAiming(const GangDriveByTask& task, const GangDriveByPed& ped,
                                        GangDriveByHooks& hooks) {
    GangDriveByAim aim;
    hooks.PedIkFlags(4, 0);
    Vector3 target{};
    if (!ped.player) {
        if (task.target < 0 || !ped.target.present) {
            if (!CoordsZero(task)) {
                target = task.coords;
            }
        } else if (CoordsZero(task)) {
            target = ped.target.kind == ShotEntityKind::Ped ? hooks.TargetBonePosition(3) // BONE_SPINE1
                                                            : ped.target.matrix.position;
        } else {
            target = TransformPoint(ped.target.matrix, task.coords);
        }
    } else {
        float range = 0.f;
        if (!PlayerAimRange(ped, range)) {
            return aim;
        }
        Vector3 source;
        const Vector3 from{ped.position.x, ped.position.y, ped.position.z + 0.7f}; // 0x858CB0
        Find3rdPersonCamTargetVector(ped.camera, range, from, source, target);
    }
    aim.ran = true;
    aim.target = target;
    // GetBonePosition(ped, 22, false), then its x and y replaced by the ped's position.
    Vector3 bone = hooks.BonePosition(22);
    bone.x = ped.position.x;
    bone.y = ped.position.y;
    float heading = GetRadianAngleBetweenPoints(target.x, target.y, bone.x, bone.y);
    float pitch = 0.f;
    if (ped.hasVehicle && ped.vehicleType == 9) {
        const float dx = bone.x - target.x, dy = bone.y - target.y;
        const float flat = std::sqrt(dx * dx + dy * dy);
        const float rise = GetRadianAngleBetweenPoints(target.z, flat, bone.z, 0.f);
        // FSUBR under the 24-bit precision control, then fsin / fcos of it.
        const double relative = static_cast<float>(static_cast<double>(heading) - VehicleHeading(ped));
        const float lean = static_cast<float>(std::sin(relative) * ped.bikeLeanAngle) + rise;
        const float cosine = static_cast<float>(std::cos(relative));
        float z = ped.vehicleMatrix.forward.z;
        if (!Above(-1.0, z)) {
            z = Below(1.0, z) ? 1.f : z;
        } else {
            z = -1.f;
        }
        pitch = static_cast<float>(follow_camera::Asin(z) * cosine) + lean;
    }
    const std::int32_t anim = task.assocAnimId >= 0 && hooks.FindAssociation(task.assocAnimId) ? task.assocAnimId : -1;
    bool flag = false;
    if (anim == gd::Lhs || anim == gd::TopRhs) {
        flag = true;
        heading = heading - kHalfPi;
        pitch = pitch * -1.f;
    } else if (anim == gd::Rhs || anim == gd::TopLhs) {
        flag = true;
        heading = heading + kHalfPi;
    } else if (anim == gd::LhsBwd || anim == gd::RhsBwd) {
        heading = heading - kPi;
        pitch = pitch * -1.f;
    }
    aim.heading = heading;
    aim.pitch = pitch;
    aim.flag = flag;
    hooks.PointGunInDirection(heading, pitch, flag, -1.f);
    return aim;
}

// 0x62D290
bool GangDriveByMakeAbortable(GangDriveByTask& task, const GangDriveByPed& ped, const WeaponInfo& info,
                              std::int32_t priority, bool eventIsDamageNotAllowed, GangDriveByHooks& hooks) {
    if (priority != 1 && priority != 2) {
        task.nextCommand = gd::CmdAbort;
        return false;
    }
    if (eventIsDamageNotAllowed) {
        return false;
    }
    task.nextCommand = gd::CmdStop;
    if (GangDriveByBlendAnimation(task, ped, info, hooks)) {
        task.lastCommand = task.nextCommand;
        if (AnimAssociationState* a = hooks.FindAssociation(task.assocAnimId)) {
            if (priority == 2) {
                a->blendDelta = -1000.f;
            } else if (!(a->flags & gd::AnimPlaying)) {
                a->flags = static_cast<std::uint16_t>(a->flags | gd::AnimPlaying);
            }
        }
    }
    if (ped.player) {
        hooks.SetFreeAiming(); // m_pPlayerData +0x34 |= 8, which only players have
        hooks.SetCanDoDriveBy(true);
    }
    if (AnimAssociationState* a = task.assocAnimId >= 0 ? hooks.FindAssociation(task.assocAnimId) : nullptr) {
        if (!(a->flags & gd::AnimPlaying)) {
            if (Above(a->blendDelta, 0.0) || (Above(a->blendAmount, 0.0) && NotBelow(a->blendDelta, 0.0))) {
                a->blendDelta = -8.f;
            }
        }
        // SetDeleteCallback(CDefaultAnimCallback::DefaultAnimCB) and m_pAnimAssoc = nullptr.
    }
    task.assocAnimId = -1;
    task.isFinished = true;
    return true;
}

// 0x62D3B0
bool GangDriveByProcessPed(GangDriveByTask& task, const GangDriveByPed& ped, const WeaponInfoTable& table,
                           GangDriveByHooks& hooks) {
    const WeaponInfo* current = table.Get(ped.weaponType, ped.weaponSkill);
    if ((current && current->fire != WeaponFire::InstantHit) || (ped.hasVehicle && !ped.canPedLeanOut) ||
        task.isFinished) {
        return true;
    }
    if (task.losCheckTime == 0) {
        task.losCheckTime = static_cast<std::uint32_t>(RandomInRange(hooks, 0, 1000)) + ped.timeInMilliseconds;
    }
    if (!task.weaponInfoSet) {
        task.weaponInfoSet = true;
        task.weaponInfoType = ped.weaponType;
        task.weaponInfoSkill = ped.weaponSkill;
    }
    const WeaponInfo* cached = table.Get(task.weaponInfoType, task.weaponInfoSkill);
    static const WeaponInfo kNoInfo{};
    const WeaponInfo& info = cached ? *cached : kNoInfo;
    if (!ped.inVehicle || !ped.hasVehicle || Below(ped.health, 1.0)) {
        GangDriveByMakeAbortable(task, ped, info, 1, false, hooks);
        return true;
    }
    if (!ped.player) {
        hooks.SetTestForShotInVehicle();
    }
    if (task.requiredAnimGroup == 0) {
        if (ped.vehicleSubType == 2) {
            task.requiredAnimGroup = gd::GroupQuad;
            task.seatRhs = false;
        } else if (ped.vehicleType == 9) {
            task.requiredAnimGroup =
                ped.bikeRideGroup == 2 && ped.seat == gd::Seat::Driver ? gd::GroupCopBike : gd::GroupBike;
            task.seatRhs = false;
        } else {
            if (ped.vehicleSubType == 0) {
                std::int32_t door = -1;
                switch (ped.seat) {
                case gd::Seat::FrontPassenger: door = 8; task.seatRhs = true; break;
                case gd::Seat::RearLeft: door = 11; task.seatRhs = false; break;
                case gd::Seat::RearRight: door = 9; task.seatRhs = true; break;
                default: break;
                }
                if (door >= 0) {
                    hooks.SetWindowOpenFlag(door);
                }
            }
            task.requiredAnimGroup = gd::GroupDriveBys;
        }
        if (!ped.player && !ped.hasWeaponObject) {
            if (const WeaponInfo* std = table.Get(ped.weaponType, 1)) {
                hooks.AddWeaponModel(std->modelId1);
            }
        }
    }
    if (ped.player) {
        SetupStaticAnimForPlayer(task, ped, hooks);
    } else {
        SetupStaticAnimForNPC(task, ped, info, hooks);
    }
    if (task.requiredAnimGroup == gd::GroupCopBike && ped.vehicleType == 9) {
        hooks.SetBikeFixLeftHand();
    }
    if (GangDriveByBlendAnimation(task, ped, info, hooks)) {
        AnimAssociationState* a = hooks.FindAssociation(task.assocAnimId);
        if (a && (a->flags & gd::AnimPlaying) && Above(a->currentTime, kFireTime) &&
            BelowOrEqual(a->currentTime - a->timeStep, kFireTime) &&
            (task.lastCommand == gd::CmdFire || task.lastCommand == gd::CmdBurst)) {
            GangDriveByFireGun(task, ped, info, hooks);
        }
        a = hooks.FindAssociation(task.assocAnimId);
        if (a) {
            const bool playing = (a->flags & gd::AnimPlaying) != 0;
            const std::int8_t next = task.nextCommand;
            if (!playing && task.attackTimer <= 0 && (next == gd::CmdFire || next == gd::CmdBurst) &&
                (Above(a->totalTime, a->currentTime) || NotBelow(a->blendDelta, 0.0))) {
                a->flags = static_cast<std::uint16_t>(a->flags | gd::AnimPlaying);
                const float half = static_cast<float>(static_cast<std::int16_t>(info.ammoClip)) * 0.5f; // 0x858B8C
                task.burstShots = static_cast<std::int8_t>(RandomInRange(hooks, 1, static_cast<std::int32_t>(half)));
                task.lastCommand = task.nextCommand;
                task.nextCommand = gd::CmdNone;
            } else {
                bool loop = playing;
                if (!playing) {
                    if (next == gd::CmdStop) {
                        a->flags = static_cast<std::uint16_t>(a->flags | gd::AnimPlaying);
                        task.lastCommand = task.nextCommand;
                        task.nextCommand = gd::CmdStop;
                    } else if (task.assocAnimId != task.requiredAnimId) {
                        a->flags = static_cast<std::uint16_t>(a->flags | gd::AnimPlaying);
                    } else {
                        loop = true;
                    }
                }
                if (loop && task.lastCommand == gd::CmdAim && playing && task.assocAnimId == task.requiredAnimId &&
                    Above(a->currentTime, kLoopStart) && BelowOrEqual(a->currentTime - a->timeStep, kLoopStart)) {
                    a->flags = static_cast<std::uint16_t>(a->flags & ~gd::AnimPlaying);
                    hooks.SetCurrentTime(*a, kLoopStart);
                }
            }
            if (task.assocAnimId == task.requiredAnimId && Above(a->currentTime, kLoopEnd) &&
                BelowOrEqual(a->currentTime - a->timeStep, kLoopEnd)) {
                if (ped.weaponState == WeaponState::Reloading && task.nextCommand <= 2) {
                    task.nextCommand = gd::CmdFire;
                    task.attackTimer = 2000;
                } else {
                    const std::int8_t n = task.nextCommand;
                    if ((n == gd::CmdFire || n == gd::CmdBurst ||
                         (task.lastCommand == gd::CmdBurst && task.burstShots > 0)) &&
                        task.inRangeToShoot) {
                        hooks.SetCurrentTime(*a, kLoopStart);
                        a->flags = static_cast<std::uint16_t>(a->flags | gd::AnimPlaying);
                        if (n > task.lastCommand) {
                            task.lastCommand = n;
                        }
                        task.nextCommand = gd::CmdNone;
                        if (task.lastCommand == gd::CmdBurst) {
                            --task.burstShots;
                        } else {
                            task.burstShots = 0;
                        }
                    } else if (n == gd::CmdAim) {
                        hooks.SetCurrentTime(*a, kLoopStart);
                        a->flags = static_cast<std::uint16_t>(a->flags & ~gd::AnimPlaying);
                        task.lastCommand = gd::CmdAim;
                        task.nextCommand = gd::CmdNone;
                        task.attackTimer = -1;
                    }
                }
            }
        }
    }
    if (task.lastCommand != 0 && task.lastCommand < 4) {
        if (AnimAssociationState* a = task.assocAnimId >= 0 ? hooks.FindAssociation(task.assocAnimId) : nullptr) {
            if (Above(a->blendAmount, 0.5) || (Above(a->blendDelta, 0.0) && !(a->flags & gd::AnimPlaying))) {
                GangDriveByProcessAiming(task, ped, hooks);
            }
        }
    }
    if (task.attackTimer < 0) {
        task.attackTimer = static_cast<std::int16_t>(RandomInRange(hooks, 200, (100 - task.frequency) * 100));
    } else {
        task.attackTimer = static_cast<std::int16_t>(task.attackTimer - ped.timeStepMs);
    }
    if (ped.player && task.nextCommand < 4) {
        task.attackTimer = 0;
        task.nextCommand = ped.padWeapon ? gd::CmdFire : gd::CmdAim;
    } else if (task.nextCommand == gd::CmdNone) {
        switch (task.lastCommand) {
        case gd::CmdAim:
            if (task.frequency != 0 || !task.inWeaponRange) {
                if (task.inRangeToShoot) {
                    task.nextCommand = gd::CmdBurst;
                } else if (task.attackTimer <= 0) {
                    task.attackTimer = static_cast<std::int16_t>(ped.timeStepMs << 1);
                }
            } else {
                task.nextCommand = gd::CmdAim;
            }
            break;
        case gd::CmdAbort:
        case gd::CmdStop:
            task.nextCommand = gd::CmdStop;
            break;
        default:
            if (task.inWeaponRange) {
                task.nextCommand = gd::CmdAim;
            }
            break;
        }
    }
    if (task.lastCommand != 4 && (task.assocAnimId < 0 || !hooks.FindAssociation(task.assocAnimId)) &&
        (task.lastCommand == gd::CmdStop || task.nextCommand == gd::CmdStop)) {
        task.isFinished = true;
    }
    if (ped.player) {
        hooks.UpdateWeapon();
    }
    const double speed = static_cast<double>(static_cast<float>(ped.vehicleMoveSpeed.x * ped.vehicleMoveSpeed.x +
                                                                ped.vehicleMoveSpeed.y * ped.vehicleMoveSpeed.y));
    if (Above(speed, 0.5)) {
        hooks.Say(0x1F);
        return false;
    }
    if (Below(speed, 0.009999999776482582)) {
        hooks.Say(0x1E);
    }
    return false;
}

void GangDriveByDestroy(GangDriveByTask& task, GangDriveByHooks& hooks) {
    if (task.animsReferenced) {
        hooks.RemoveAnimBlockRef(task.requiredAnimGroup);
        task.animsReferenced = false;
    }
    task.assocAnimId = -1;
}

}
