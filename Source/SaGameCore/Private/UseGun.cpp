#include "UseGun.h"

#include "ClothesBuilder.h"
#include "FollowCameraMath.h"

#include <cmath>

// Float operations here round like x87 with the precision control at 24 bits (each result is a
// float); fsin, fcos, fpatan and pow results stay unrounded until the next operation.
namespace sa {

namespace {

using follow_camera::Atan2;
using follow_camera::Bits;
using follow_camera::kPi;
using follow_camera::kTwoPi;
using follow_camera::Normalise;
using follow_camera::Pow;
using follow_camera::ToFloat;

constexpr float kDegrees = Bits(0x42652EE0);      // 0x859878: 180 / pi
constexpr float kHalfDegree = Bits(0x3C0EFA35);   // 0x8631D4: pi / 360
constexpr float kSkipAimLeft = Bits(0x400074CC);  // 0x86D61C: 115 degrees
constexpr float kSkipAimRight = Bits(0xC011361E); // 0x86D620: -130 degrees
constexpr float kSkipAimDead = Bits(0x3F32B8C3);  // 0x86D624: 40 degrees
constexpr float kFireOriginZ = Bits(0x3E19999A);  // 0x86D628: 0.15
constexpr float kStandFade = Bits(0x3E23D70A);    // 0x86D748: 0.16
constexpr float kCounterDecay = Bits(0x3F75C28F); // 0x8D2E64: 0.96
constexpr float kIkSpeed = 0.5f;                  // 0x8D2E70
constexpr std::int32_t kIkBlendMs = 250;          // 0x8D2E74
constexpr std::int32_t kGunFlashMs = 250;         // 0x8D2E88
constexpr std::int32_t kBoneSpine1 = 3, kBoneRightUpperArm = 0x16, kBoneRightHand = 0x18, kBoneLeftHand = 0x22;

// CAnimBlendAssociation::m_Flags bit 0.
bool Playing(const AnimBlendAssociation& a) { return (a.flags & kAnimPlaying) != 0; }

struct UseGunFinishCallback {
    UseGunTask* task;
    void operator()(AnimBlendAssociation& association) const { task->FinishGunAnim(association); }
};

// CWeaponInfo::GetAnimLoopStart / End / Fire by ducking (0x608F00, 0x608F20, 0x61C150).
float LoopStart(const WeaponInfo& info, bool ducking) { return ducking ? info.animLoop2Start : info.animLoopStart; }
float LoopEnd(const WeaponInfo& info, bool ducking) { return ducking ? info.animLoop2End : info.animLoopEnd; }
float LoopFire(const WeaponInfo& info, bool ducking) { return ducking ? info.animLoop2Fire : info.animLoopFire; }

}

const LimbMovementInfo& TorsoLimbInfo() {
    static constexpr LimbMovementInfo kInfo{Bits(0x3F5F66F3), Bits(0xBF5F66F3), Bits(0x3D567750),
                                            Bits(0x3F860A92), Bits(0xBF75BE0C), Bits(0x3DB2B8C3)};
    return kInfo;
}

std::int32_t MoveLimb(float& yaw, float& pitch, float targetYaw, float targetPitch, const LimbMovementInfo& info) {
    std::int32_t result = 1;
    if (std::fabs(yaw - targetYaw) < info.yawD) {
        yaw = targetYaw;
        result = 2;
    } else if (yaw < targetYaw) {
        yaw = yaw + info.yawD;
    } else if (yaw > targetYaw) {
        yaw = yaw - info.yawD;
    }
    if (yaw > info.maxYaw) {
        yaw = info.maxYaw;
        result = 0;
    } else if (yaw < info.minYaw) {
        yaw = info.minYaw;
        result = 0;
    }
    if (std::fabs(pitch - targetPitch) < info.pitchD) {
        pitch = targetPitch;
    } else if (pitch < targetPitch) {
        pitch = pitch + info.pitchD;
        result = 1;
    } else if (pitch > targetPitch) {
        pitch = pitch - info.pitchD;
        result = 1;
    }
    if (pitch > info.maxPitch) {
        pitch = info.maxPitch;
        return 0;
    }
    if (pitch < info.minPitch) {
        pitch = info.minPitch;
        return 0;
    }
    return result;
}

std::int32_t MoveLimbBlended(float& yaw, float& pitch, float targetYaw, float targetPitch,
                             const LimbMovementInfo& info, float blend) {
    std::int32_t result = 1;
    yaw = targetYaw * blend;
    pitch = targetPitch * blend;
    if (yaw > info.maxYaw) {
        yaw = info.maxYaw;
        result = 0;
    } else if (yaw < info.minYaw) {
        yaw = info.minYaw;
        result = 0;
    }
    if (pitch > info.maxPitch) {
        pitch = info.maxPitch;
        return 0;
    }
    if (pitch < info.minPitch) {
        pitch = info.minPitch;
        return 0;
    }
    if (result != 0 && blend > 0.9f) {
        return 2;
    }
    return result;
}

void RtQuatRotatePostConcat(Quaternion& q, const Vector3& axis, float degrees) {
    const float half = degrees * kHalfDegree;
    const float s = ToFloat(std::sin(static_cast<double>(half)));
    const float c = ToFloat(std::cos(static_cast<double>(half)));
    std::array<float, 3> n{};
    RwV3dNormalize(n, {axis.x, axis.y, axis.z});
    const float ax = s * n[0];
    const float ay = n[1] * s;
    const float az = n[2] * s;
    const Quaternion p = q;
    q.w = p.w * c - ((p.y * ay + p.x * ax) + p.z * az);
    q.x = ((p.z * ay - az * p.y) + ax * p.w) + p.x * c;
    q.y = ((p.x * az - p.z * ax) + p.y * c) + ay * p.w;
    q.z = ((p.y * ax - ay * p.x) + az * p.w) + p.z * c;
}

bool PointGunInDirection(PedIk& ik, Quaternion& upperTorso, float currentRotation, const Vector3& matrix2At,
                         float heading, float pitch, bool flag, float blend) {
    const float angle = LimitRadianAngle(heading - currentRotation);
    ik.flags = (ik.flags & ~ped_ik_flag::GunReachedTarget) | ped_ik_flag::TorsoUsed;
    bool canReach = true;
    const std::int32_t moved = blend < 0.0f
        ? MoveLimb(ik.torsoYaw, ik.torsoPitch, angle, pitch, TorsoLimbInfo())
        : MoveLimbBlended(ik.torsoYaw, ik.torsoPitch, angle, pitch, TorsoLimbInfo(), blend);
    if (moved == 0) {
        canReach = false;
    } else if (moved == 2) {
        ik.flags |= ped_ik_flag::GunReachedTarget;
    }
    const float turned = ToFloat(Atan2(-matrix2At.y, -matrix2At.x) - static_cast<double>(currentRotation));
    const float around = -LimitRadianAngle(turned);
    const double sine = std::sin(static_cast<double>(around));
    const double cosine = std::cos(static_cast<double>(around));
    const Vector3 axis = flag ? Vector3{0.0f, ToFloat(cosine), ToFloat(sine)} : Vector3{0.0f, ToFloat(-sine), ToFloat(cosine)};
    RtQuatRotatePostConcat(upperTorso, axis, ik.torsoPitch * kDegrees);
    RtQuatRotatePostConcat(upperTorso, {1.0f, 0.0f, 0.0f}, ik.torsoYaw * kDegrees);
    return canReach;
}

void RotateTorsoForArm(Quaternion& neck, Quaternion& upperTorso, float currentRotation, const Vector3& pedPosition,
                       const Vector3& target) {
    constexpr float kLeft = Bits(0x3F490FDB), kLeftMost = Bits(0x3F490FDB), kRight = Bits(0xBF860A92), kRightMost = Bits(0xBEB2B8C3);
    // The heading to the target stays unrounded until the first subtraction.
    const double heading = Atan2(-(target.x - pedPosition.x), target.y - pedPosition.y);
    float difference;
    if (heading > static_cast<double>(currentRotation + kPi)) {
        difference = ToFloat(heading - static_cast<double>(kTwoPi)) - currentRotation;
    } else if (heading < static_cast<double>(currentRotation - kPi)) {
        difference = ToFloat(heading + static_cast<double>(kTwoPi)) - currentRotation;
    } else {
        difference = ToFloat(heading - static_cast<double>(currentRotation));
    }
    float turn;
    if (difference > kLeft) {
        turn = difference - kLeft;
        if (turn > kLeftMost) {
            turn = kLeftMost;
        }
    } else if (difference < kRight) {
        turn = difference - kRight;
        if (turn < kRightMost) {
            turn = kRightMost;
        }
    } else {
        return;
    }
    if (turn == 0.0f) {
        return;
    }
    // bRotateWithNeck (0x8D2354) is set: half for the neck, half for the torso.
    const float half = turn * 0.5f;
    RtQuatRotatePostConcat(neck, {1.0f, 0.0f, 0.0f}, half * kDegrees);
    RtQuatRotatePostConcat(upperTorso, {1.0f, 0.0f, 0.0f}, half * kDegrees);
}

bool IsUseGunCallback(const AnimBlendAssociation& association) {
    return association.callback && association.callback.target<UseGunFinishCallback>() != nullptr;
}

UseGunTask::UseGunTask(const UseGunEntity* entity, const Vector3& position, std::int8_t command,
                       std::uint16_t burst, bool immediate)
    : nextCommand(command), targetPosition(position), burstLength(burst), aimImmediate(immediate) {
    SetTarget(entity);
}

UseGunTask::~UseGunTask() {
    // 0x61DF30.
    if (anim) {
        anim->SetDeleteCallback(nullptr);
    }
}

void UseGunTask::SetTarget(const UseGunEntity* entity) {
    hasTarget = entity != nullptr;
    target = entity ? *entity : UseGunEntity{};
}

void UseGunTask::DropAnim() {
    // SetDeleteCallback(CDefaultAnimCallback::DefaultAnimCB, nullptr); m_Anim = nullptr.
    anim->SetDeleteCallback(nullptr);
    anim = nullptr;
}

void UseGunTask::FinishGunAnim(AnimBlendAssociation& association) {
    if (burstShots > 0 && (association.animId == gun_anim::Reload || association.animId == gun_anim::CrouchReload) &&
        lastCommand == gun_command::Reload && nextCommand < gun_command::EndLeisure) {
        nextCommand = gun_command::Reload;
    }
    if (anim == &association) {
        anim = nullptr;
    }
}

bool UseGunTask::ControlGun(UseGunPed& ped, UseGunHost& host, const UseGunEntity* entity, std::int8_t command) {
    inControl = true;
    const bool same = entity ? (hasTarget && entity->id == target.id) : !hasTarget;
    if (!same) {
        SetTarget(entity);
        AbortIk(ped, host);
        armIk = false;
        lookIk = false;
    } else if (entity) {
        target = *entity;
    }
    if (command > nextCommand) {
        nextCommand = command;
    }
    return true;
}

bool UseGunTask::ControlGunMove(float x, float y, float timeStep) {
    return ControlGunMoveStep(x, y, timeStep * 0.07f);
}

bool UseGunTask::ControlGunMoveStep(float x, float y, float limit) {
    const auto approach = [limit](float& current, float wanted) {
        const float delta = wanted - current;
        if (delta > limit) {
            current = limit + current;
        } else if (delta < -limit) {
            current = current - limit;
        } else {
            current = wanted;
        }
    };
    approach(moveY, y);
    approach(moveX, x);
    hasMoveControl = true;
    return true;
}

bool UseGunTask::PlayerPassiveControlGun() {
    inControl = true;
    if (lastCommand < gun_command::Fire && nextCommand < gun_command::Fire) {
        nextCommand = gun_command::EndLeisure;
        return true;
    }
    return false;
}

void UseGunTask::StartCountDown(std::uint8_t frames, bool keepSmaller) {
    if (!keepSmaller || !(countDown < frames)) {
        countDown = frames;
    }
    hasFiredGun = false;
}

void UseGunTask::AbortIk(UseGunPed& ped, UseGunHost& host) {
    if (armIk) {
        if (host.IkIsArmPointing(0)) {
            host.IkAbortPointArm(0, kIkBlendMs);
        }
        if (host.IkIsArmPointing(1)) {
            host.IkAbortPointArm(1, kIkBlendMs);
        }
        armIk = false;
    }
    if (lookIk) {
        if (host.IkIsLooking()) {
            host.IkAbortLookAt(kIkBlendMs);
        }
        lookIk = false;
    }
    ped.ik.flags &= ~ped_ik_flag::EverythingUsed;
}

void UseGunTask::ClearAnim(UseGunPed& ped, UseGunHost& host) {
    if (anim) {
        if (anim->blendAmount > 0.0f && !(anim->blendDelta < 0.0f)) {
            anim->blendDelta = -8.0f;
        }
        anim->SetDeleteCallback(nullptr);
    }
    anim = nullptr;
    if (lastCommand < gun_command::EndLeisure) {
        lastCommand = gun_command::None;
    }
    AbortIk(ped, host);
}

void UseGunTask::End(UseGunPed& ped, UseGunHost& host) {
    // 0x62AF27: AbortIK, m_fAttackButtonCounter = 0.
    AbortIk(ped, host);
    if (ped.weapons.hasPlayerData) {
        ped.weapons.attackButtonCounter = 0.0f;
    }
}

bool UseGunTask::MakeAbortable(UseGunPed& ped, const UseGunInputs& in, UseGunHost& host, std::int32_t priority) {
    if (priority != 1 && priority != 2) {
        nextCommand = gun_command::EndLeisure;
        return false;
    }
    RemoveStanceAnims(ped, in);
    if (priority == 2) {
        in.anims->BlendAnimation(ped.clump, ped.animGroup, gun_anim::Idle, 1000.0f);
    }
    if (anim) {
        if (priority == 2) {
            anim->blendDelta = -1000.0f;
        }
        DropAnim();
    }
    finished = true;
    End(ped, host);
    return true;
}

void UseGunTask::RemoveStanceAnims(UseGunPed& ped, const UseGunInputs& in) {
    if (anim && !Playing(*anim) && anim->hierarchy->totalTime > anim->currentTime) {
        if (weaponInfo && weaponInfo->animLoopStart == anim->currentTime) {
            anim->SetCurrentTime(weaponInfo->animLoopEnd);
        }
        anim->flags |= kAnimPlaying;
    }
    bool stance = false;
    for (const std::int32_t id : {gun_anim::GunStand, gun_anim::GunMoveFwd, gun_anim::GunMoveL, gun_anim::GunMoveBwd,
                                  gun_anim::GunMoveR}) {
        if (AnimBlendAssociation* a = RpAnimBlendClumpGetAssociation(ped.clump, id)) {
            a->flags |= kAnimBlendAutoRemove;
            stance = true;
        }
    }
    ped.physics.moveState = 1;
    ped.swimmingMoveState = 1;
    if (!stance) {
        return;
    }
    if (ped.IsPlayer() && in.hasPad) {
        const float upDown = static_cast<float>(in.padWalkUpDown);
        const float leftRight = static_cast<float>(in.padWalkLeftRight);
        if (upDown > 50.0f || upDown < -50.0f || leftRight > 50.0f || leftRight < -50.0f) {
            if (AnimBlendAssociation* walk = in.anims->BlendAnimation(ped.clump, ped.animGroup, gun_anim::Walk, 8.0f)) {
                walk->flags |= kAnimPlaying;
            }
            ped.physics.moveState = 4;
            ped.swimmingMoveState = 4;
            if (ped.weapons.hasPlayerData) {
                ped.moveBlendRatio = 1.0f;
            }
            return;
        }
    }
    if (AnimBlendAssociation* idle = in.anims->BlendAnimation(ped.clump, ped.animGroup, gun_anim::Idle, 8.0f)) {
        idle->flags |= kAnimPlaying;
    }
    if (nextCommand == gun_command::EndLeisure && ped.animGroup != 0x39 && ped.animGroup != 0x3A &&
        ped.animGroup != 0x3B) {
        in.anims->BlendAnimation(ped.clump, 0, gun_anim::Gun2Idle, 8.0f);
    }
}

void UseGunTask::StartAnim(UseGunPed& ped, const UseGunInputs& in, UseGunHost& host) {
    const bool ducking = ped.Ducking();
    const bool duck = ducking && host.HasDuckTask();
    if (anim) {
        if (nextCommand == gun_command::EndNow && anim->blendDelta > -8.0f && anim->blendAmount > 0.0f &&
            lastCommand < gun_command::Reload) {
            anim->blendDelta = -8.0f;
        }
        DropAnim();
    }
    const WeaponInfo& info = *weaponInfo;
    const std::int8_t command = nextCommand;
    switch (command) {
    case gun_command::Aim:
    case gun_command::Fire:
    case gun_command::FireBurst: {
        if (command == gun_command::Aim) {
            const bool moving = moveX != 0.0f || moveY != 0.0f;
            if ((moving && !info.Has(weapon_flag::MoveFire)) || (duck && host.DuckInUseByOtherTasks())) {
                if (lastCommand == gun_command::Fire || lastCommand == gun_command::FireBurst) {
                    lastCommand = gun_command::Aim;
                }
                return;
            }
        } else if (duck && host.DuckStopFireGun()) {
            return;
        }
        if (command == gun_command::FireBurst) {
            burstShots = static_cast<std::int16_t>(burstLength);
        }
        const std::int32_t id = ducking && info.Has(weapon_flag::CrouchFire) ? gun_anim::CrouchFire : gun_anim::Fire;
        anim = in.anims->BlendAnimation(ped.clump, info.animGroup, id, 8.0f);
        if (!anim) {
            break; // the exe would crash on a group without the clip
        }
        if (lastCommand == gun_command::Reload && info.Has(weapon_flag::Reload2Start)) {
            anim->SetCurrentTime(LoopStart(info, ducking));
            anim->flags &= ~kAnimPlaying;
        }
        anim->SetFinishCallback(UseGunFinishCallback{this});
        break;
    }
    case gun_command::Reload: {
        if (duck && host.DuckStopFireGun()) {
            return;
        }
        if (lastCommand != gun_command::Reload) {
            burstShots = info.Has(weapon_flag::TwinPistol) ? 2 : 1;
        }
        if (burstShots <= 0) {
            nextCommand = gun_command::None;
            break;
        }
        const std::int32_t id = ducking && info.Has(weapon_flag::CrouchFire) ? gun_anim::CrouchReload : gun_anim::Reload;
        anim = in.anims->BlendAnimation(ped.clump, info.animGroup, id, 8.0f);
        if (anim) {
            anim->Start(0.0f);
            anim->SetFinishCallback(UseGunFinishCallback{this});
        }
        --burstShots;
        break;
    }
    case gun_command::PistolWhip: {
        if (duck && host.DuckInUseByOtherTasks()) {
            return;
        }
        anim = in.anims->BlendAnimation(ped.clump, in.pistolWhipAnimGroup, gun_anim::Fight1 | (ducking ? 1 : 0), 8.0f);
        if (anim) {
            anim->SetFinishCallback(UseGunFinishCallback{this});
        }
        break;
    }
    case gun_command::None:
    case gun_command::EndLeisure:
    case gun_command::EndNow:
        RemoveStanceAnims(ped, in);
        finished = true;
        break;
    default:
        break;
    }
    lastCommand = nextCommand;
    nextCommand = gun_command::None;
}

void UseGunTask::SetMoveAnim(UseGunPed& ped, const UseGunInputs& in, UseGunHost& host) {
    AnimBlendAssociation* stand = RpAnimBlendClumpGetAssociation(ped.clump, gun_anim::GunStand);
    AnimBlendAssociation* forward = RpAnimBlendClumpGetAssociation(ped.clump, gun_anim::GunMoveFwd);
    AnimBlendAssociation* left = RpAnimBlendClumpGetAssociation(ped.clump, gun_anim::GunMoveL);
    AnimBlendAssociation* backward = RpAnimBlendClumpGetAssociation(ped.clump, gun_anim::GunMoveBwd);
    AnimBlendAssociation* right = RpAnimBlendClumpGetAssociation(ped.clump, gun_anim::GunMoveR);
    if (ped.Ducking()) {
        if (host.HasDuckTask() && (lastCommand == gun_command::Fire || lastCommand == gun_command::FireBurst ||
                                   lastCommand == gun_command::Reload)) {
            host.DuckForceStopMove();
        }
        moveX = moveY = 0.0f;
        hasMoveControl = false;
        return;
    }
    const WeaponInfo& info = *weaponInfo;
    float sum = 0.0f, length = 0.0f;
    if (hasMoveControl && (lastCommand != gun_command::Fire || info.Has(weapon_flag::MoveFire))) {
        sum = std::fabs(moveY) + std::fabs(moveX);
        length = std::sqrt(moveX * moveX + moveY * moveY);
    }
    // The move vector steps by timeStep * 0.07 a frame (0.117 at 30 FPS) and is dropped below
    // 0.1: a threshold of one frame's step. Sim-rate compares it with this step's share, else a
    // step under 1/21 s never lets the vector grow (docs/notes/sim-rate.ru.md).
    if (sum < in.rate.PerFrame(0.1f)) {
        AnimBlendAssociation* idle;
        if (info.Has(weapon_flag::AimWithArm)) {
            ped.physics.moveState = 1;
            const std::int32_t type = ped.physics.pedType;
            if ((type >= 7 && type <= 0xF) || type == 6) {
                idle = in.anims->BlendAnimation(ped.clump, 0, gun_anim::GangGunStand, 4.0f);
            } else {
                idle = in.anims->BlendAnimation(ped.clump, ped.animGroup, gun_anim::Idle, 8.0f);
            }
        } else {
            idle = in.anims->BlendAnimation(ped.clump, 0, gun_anim::GunStand, 8.0f);
        }
        const std::array<AnimBlendAssociation*, 4> moves{forward, left, backward, right};
        for (AnimBlendAssociation* move : moves) {
            if (move) {
                move->flags &= ~kAnimPlaying;
            }
        }
        if (idle && idle->blendAmount > 0.95f) {
            for (AnimBlendAssociation* move : moves) {
                if (move) {
                    move->SetCurrentTime(0.0f);
                }
            }
        }
        moveX = moveY = 0.0f;
        hasMoveControl = false;
        return;
    }
    if (info.Has(weapon_flag::AimWithArm)) {
        std::int32_t id;
        if (moveX > 0.75f) {
            id = gun_anim::GunMoveR;
        } else if (moveX < -0.75f) {
            id = gun_anim::GunMoveL;
        } else if (moveY > 0.0f) {
            id = gun_anim::GunMoveBwd;
        } else {
            id = gun_anim::GunMoveFwd;
        }
        if (AnimBlendAssociation* move = in.anims->BlendAnimation(ped.clump, 0, id, 8.0f)) {
            move->flags |= kAnimPlaying;
        }
        ped.physics.moveState = 0;
        return;
    }
    float share = 1.0f;
    // CTimer::GetTimeStep: the aim walk's frame when it has its own rate (WeaponTickRate.h).
    const float timeStep = in.moveTimeStep >= 0.0f ? in.moveTimeStep : in.timeStep;
    if (stand) {
        if (!(stand->blendDelta < 0.0f)) {
            stand->blendDelta = 0.0f;
            float faded = stand->blendAmount - timeStep * kStandFade;
            if (0.0f > faded) {
                faded = 0.0f;
            }
            stand->blendAmount = faded;
        }
        float amount = timeStep * stand->blendDelta * 0.02f + stand->blendAmount;
        if (1.0f < amount) {
            amount = 1.0f;
        } else if (0.0f > amount) {
            amount = 0.0f;
        }
        share = 1.0f - amount;
    }
    const float inverse = 1.0f / sum;
    const float x = inverse * moveX * share;
    const float y = inverse * moveY * share;
    const auto run = [&](AnimBlendAssociation* from, AnimBlendAssociation*& to, std::int32_t id, float amount) {
        if (from) {
            from->blendAmount = 0.0f;
            from->blendDelta = 0.0f;
        }
        if (!to) {
            to = in.anims->AddAnimation(ped.clump, 0, id);
        }
        if (!to) {
            return;
        }
        to->blendAmount = amount;
        to->blendDelta = 0.0f;
        to->flags |= kAnimPlaying;
        to->speed = info.moveSpeed * length;
    };
    if (x > 0.0f) {
        run(left, right, gun_anim::GunMoveR, x);
    } else if (x < 0.0f) {
        run(right, left, gun_anim::GunMoveL, -x);
    }
    if (y < 0.0f) {
        run(backward, forward, gun_anim::GunMoveFwd, -y);
    } else if (y > 0.0f) {
        run(forward, backward, gun_anim::GunMoveBwd, y);
    }
    if (lastCommand == gun_command::Aim && anim && anim->blendAmount > 0.0f && !(anim->blendDelta < 0.0f) &&
        !info.Has(weapon_flag::MoveAim)) {
        anim->blendDelta = -4.0f;
    }
    hasMoveControl = false;
}

void UseGunTask::AimGun(UseGunPed& ped, const UseGunInputs& in, UseGunHost& host) {
    float speed = kIkSpeed;
    std::int32_t blendMs = kIkBlendMs;
    if (aimImmediate) {
        blendMs = 0;
        speed = 1.0f;
        aimImmediate = false;
    }
    const WeaponInfo& info = *weaponInfo;
    if (!ped.Ducking() && info.Has(weapon_flag::AimWithArm)) {
        ped.ik.flags = (ped.ik.flags | ped_ik_flag::UseArm) & ~ped_ik_flag::EverythingUsed;
    } else {
        if (!(ped.ik.flags & ped_ik_flag::EverythingUsed)) {
            AbortIk(ped, host);
        }
        ped.ik.flags = (ped.ik.flags & ~ped_ik_flag::UseArm) | ped_ik_flag::EverythingUsed;
    }
    const bool twin = info.Has(weapon_flag::TwinPistol);
    const auto leftFree = [&] { return (ped.physics.pedFlags[2] & gun_ped_flag::LeftArmBlocked) == 0; };
    const auto pointArms = [&](UseGunIkEntity entity, std::int32_t bone, const Vector3* position) {
        host.IkPointArm(0, entity, bone, position, speed, blendMs);
        if (twin && leftFree()) {
            host.IkPointArm(1, entity, bone, position, speed, blendMs);
        }
        armIk = true;
    };
    const Vector3& t = targetPosition;
    if (hasTarget) {
        Vector3 point;
        if (target.isPed) {
            point = ped.weapons.hasPlayerData ? host.TargetTransformedBonePosition(ped.targetBoneOffset, ped.targetBone)
                                              : host.TargetBonePosition(kBoneSpine1);
        } else {
            point = target.position;
        }
        if (!ped.IsPlayer()) {
            host.Say(0xDC);
        }
        if (ped.ik.flags & ped_ik_flag::UseArm) {
            if (!(armIk && lookIk)) {
                std::int32_t bone = -1;
                if (target.isPed) {
                    bone = ped.IsPlayer() ? ped.targetBone : kBoneSpine1;
                }
                if (!lookIk && anim->blendAmount > 0.98f) {
                    host.IkLookAt(UseGunIkEntity::Target, bone, nullptr);
                    lookIk = true;
                }
                if (!armIk) {
                    pointArms(UseGunIkEntity::Target, bone, nullptr);
                }
            }
            host.RotateTorsoForArm(target.position);
        } else {
            host.PointGunAtPosition(point, anim->blendAmount);
        }
    } else if (ped.ik.flags & ped_ik_flag::UseArm) {
        if (ped.weapons.hasPlayerData && (ped.weapons.playerFlags & 8) != 0 && t.x == 0.0f && t.y == 0.0f &&
            (in.camera.cam0Mode == 0x35 || in.camera.cam0Mode == 0x41)) {
            const Vector3& p = ped.physics.matrix.position;
            Vector3 source, aim;
            Find3rdPersonCamTargetVector(in.camera, 20.0f, {p.x + 0.0f, p.y + 0.0f, p.z + 0.7f}, source, aim);
            if (anim->blendAmount > 0.98f) {
                host.IkLookAt(UseGunIkEntity::None, -1, &aim);
                lookIk = true;
            }
            pointArms(UseGunIkEntity::None, -1, &aim);
            host.RotateTorsoForArm(aim);
        } else if (!(armIk && lookIk)) {
            if (t.x != 0.0f && t.y != 0.0f) {
                if (anim->blendAmount > 0.98f) {
                    host.IkLookAt(UseGunIkEntity::None, -1, &t);
                }
                pointArms(UseGunIkEntity::None, -1, &t);
            } else {
                const Vector3 ahead{0.0f, 2.0f, 0.0f};
                if (anim->blendAmount > 0.98f && !lookIk) {
                    host.IkLookAt(UseGunIkEntity::Self, kBoneRightUpperArm, &ahead);
                    lookIk = true;
                }
                pointArms(UseGunIkEntity::Self, kBoneRightUpperArm, &ahead);
            }
        }
    } else if (t.x != 0.0f && t.y != 0.0f) {
        host.PointGunAtPosition(t, anim->blendAmount);
    } else if (ped.IsPlayer()) {
        host.PointGunInDirection(ped.physics.currentRotation, ped.lookPitch, false, anim->blendAmount);
    } else {
        host.PointGunInDirection(ped.lookDirection, 0.0f, false, anim->blendAmount);
    }
    if (twin && !leftFree() && host.IkIsArmPointing(1)) {
        host.IkAbortPointArm(1, kIkBlendMs);
    }
}

void UseGunTask::FireGun(UseGunPed& ped, UseGunHost& host, bool leftHand) {
    Vector3 origin{};
    Vector3 barrel = weaponInfo->fireOffset;
    if (!(ped.physics.pedFlags[2] & gun_ped_flag::CalledPreRender)) {
        origin = ped.physics.matrix.position;
        origin.z = origin.z + 0.7f;
        barrel = origin;
        if (ped.ik.flags & ped_ik_flag::UseArm) {
            ped.ik.flags |= ped_ik_flag::GunReachedTarget;
        }
    } else {
        const std::int32_t hand = leftHand ? kBoneLeftHand : kBoneRightHand;
        origin = host.BonePosition(hand);
        origin.z = (kFireOriginZ + barrel.z) + origin.z;
        barrel = host.TransformedBonePosition(barrel, hand);
        if (ped.ik.flags & ped_ik_flag::UseArm) {
            if (host.IkIsFacingTarget(leftHand ? 2 : 1)) {
                ped.ik.flags |= ped_ik_flag::GunReachedTarget;
            } else {
                ped.ik.flags &= ~ped_ik_flag::GunReachedTarget;
            }
        }
    }
    const bool position = targetPosition.x != 0.0f && targetPosition.y != 0.0f;
    host.FireWeapon(origin, barrel, position ? &targetPosition : nullptr);
    if (ped.weapons.Active().state == WeaponState::Firing) {
        host.GunFlash(kGunFlashMs, leftHand);
    }
}

void UseGunTask::SetPedPosition(UseGunPed& ped, const UseGunInputs& in, UseGunHost& host) {
    if (weaponInfo != in.weaponInfo->Get(ped.weapons.Active().type, ped.weaponSkill)) {
        return;
    }
    if (firing & 1) {
        FireGun(ped, host, false);
    }
    if (firing & 2) {
        FireGun(ped, host, true);
    }
    firing = 0;
}

bool UseGunTask::ProcessPed(UseGunPed& ped, const UseGunInputs& in, UseGunHost& host) {
    if (lookIk && !host.IkIsLooking()) {
        lookIk = false;
    }
    if (armIk && !host.IkIsArmPointing(0)) {
        armIk = false;
    }
    firing = 0;
    PedWeapons& weapons = ped.weapons;
    const WeaponInfo* current = in.weaponInfo->Get(weapons.Active().type, ped.weaponSkill);
    if (!weaponInfo) {
        if (weapons.hasPlayerData && weapons.chosenWeapon != weapons.activeSlot) {
            return false;
        }
        weaponInfo = current;
        if (!current || current->fire == WeaponFire::Melee || current->Has(weapon_flag::Throw)) {
            finished = true;
            weaponInfo = nullptr;
            End(ped, host);
            return true;
        }
        moveX = moveY = 0.0f;
    } else if (weaponInfo != current) {
        MakeAbortable(ped, in, host, 1);
    }
    const WeaponInfo& info = *weaponInfo;
    if (!info.Has(weapon_flag::FirstPerson) || !weapons.hasPlayerData) {
        ped.physics.pedFlags[2] |= gun_ped_flag::TestForBlockedPositions;
    }
    const auto finish = [&] {
        RemoveStanceAnims(ped, in);
        End(ped, host);
        return true;
    };
    if (finished) {
        return finish();
    }
    if (weapons.hasPlayerData && weapons.attackButtonCounter > 0.0f) {
        weapons.attackButtonCounter =
            ToFloat(Pow(kCounterDecay, in.timeStep) * static_cast<double>(weapons.attackButtonCounter));
    }
    if (!inControl) {
        hasFiredGun = false;
        moveX = moveY = 0.0f;
        const std::uint8_t count = countDown;
        countDown = static_cast<std::uint8_t>(count - 1);
        if (count != 0) {
            return false;
        }
        finished = true;
        return finish();
    }
    countDown = 0xFF;
    const bool ducking = ped.Ducking();
    const std::uint32_t flags2 = ped.physics.pedFlags[2];
    const bool blocked = ducking ? (flags2 & gun_ped_flag::DuckRightArmBlocked) != 0
                                 : (flags2 & gun_ped_flag::RightArmBlocked) != 0 && !info.Has(weapon_flag::AimWithArm);
    // 0x62A56D: the move animations, then the command for the next frame.
    const auto leave = [&] {
        // in.moveTick: not in the exe, the aim walk's own frame rate (WeaponTickRate.h).
        if (in.moveTick && (!info.Has(weapon_flag::AimWithArm) || ped.Ducking() || hasMoveControl)) {
            SetMoveAnim(ped, in, host);
        }
        if (nextCommand < gun_command::EndLeisure) {
            if (nextCommand != gun_command::Reload ||
                (lastCommand != gun_command::Fire && lastCommand != gun_command::FireBurst)) {
                nextCommand = gun_command::None;
            }
        }
        inControl = false;
        return false;
    };
    bool start = true; // 0x62A54D
    if (blocked) {
        if (lastCommand != gun_command::PistolWhip && !(nextCommand == gun_command::PistolWhip && !anim)) {
            if (anim) {
                anim->blendDelta = -4.0f;
                anim->flags = static_cast<std::uint16_t>((anim->flags & ~kAnimPlaying) | kAnimBlendAutoRemove);
                start = false;
            } else if (nextCommand >= gun_command::Aim && nextCommand <= gun_command::FireBurst) {
                start = false;
            }
            if (!start) {
                AbortIk(ped, host);
                losBlocked = true;
                if (lastCommand == gun_command::FireBurst) {
                    lastCommand = gun_command::Aim;
                }
                return leave();
            }
        }
    } else if (nextCommand == gun_command::PistolWhip && lastCommand <= gun_command::FireBurst) {
        if (anim) {
            anim->SetDeleteCallback(nullptr);
        }
        anim = nullptr;
        AbortIk(ped, host);
    }
    if (!anim) {
        StartAnim(ped, in, host);
        if (!anim) {
            AbortIk(ped, host);
        }
        return leave();
    }

    // 0x62A657: the command's animation is playing.
    AnimBlendAssociation* a = anim;
    const std::int8_t last = lastCommand;
    const auto fadeOut = [](AnimBlendAssociation& association) {
        if (!(association.blendDelta < 0.0f)) {
            association.blendDelta = -4.0f;
        }
    };
    if (last == gun_command::Reload) {
        if (a->animId != gun_anim::Reload && a->animId != gun_anim::CrouchReload) {
            fadeOut(*a);
        }
    } else if (last == gun_command::PistolWhip) {
        const float hitTime = in.pistolWhipTime[ducking ? 1 : 0];
        if (a->blendAmount > 0.9f && !(a->blendDelta < 0.0f) && a->currentTime > hitTime &&
            (a->currentTime - a->timeStep) <= hitTime) {
            host.PistolWhipHit(ducking);
        }
        if (hasTarget) {
            const Vector3& p = ped.physics.matrix.position;
            const float dx = target.position.x - p.x;
            const float dy = target.position.y - p.y;
            ped.physics.aimingRotation = ToFloat(Atan2(-dx, dy));
        }
    } else if (last <= 0) {
        if (last == 0 && a->blendAmount > 0.0f) {
            fadeOut(*a);
        }
    } else if (last < gun_command::Reload && !(a->blendDelta < 0.0f)) {
        const float begin = LoopStart(info, ducking);
        const float end = LoopEnd(info, ducking);
        const float fire = LoopFire(info, ducking);
        const float secondFire = (end - begin) * 0.5f + fire;
        const bool reloading = weapons.Active().state == WeaponState::Reloading;
        const auto firingCommand = [&] { return lastCommand == gun_command::Fire || lastCommand == gun_command::FireBurst; };
        const auto wantsFire = [&] { return nextCommand == gun_command::Fire || nextCommand == gun_command::FireBurst; };
        if (firingCommand()) {
            if (!(a->blendAmount < 0.99f) && !reloading) {
                if (!Playing(*a) && a->currentTime == begin) {
                    a->flags |= kAnimPlaying;
                }
            } else if (Playing(*a) && !(a->currentTime < begin) && (a->currentTime - a->timeStep) < begin) {
                a->flags &= ~kAnimPlaying;
                a->SetCurrentTime(begin);
            }
        }
        if (info.Has(weapon_flag::ContinuousFire)) {
            if (firingCommand() && a->currentTime > begin && a->currentTime < end && Playing(*a)) {
                if (!hasFiredGun || (lastCommand == gun_command::FireBurst && burstShots > 0) || wantsFire()) {
                    firing |= 1;
                    hasFiredGun = true;
                    if (nextCommand > lastCommand) {
                        lastCommand = nextCommand;
                    }
                    nextCommand = gun_command::None;
                    if (lastCommand == gun_command::FireBurst && burstShots > 0) {
                        --burstShots;
                    } else {
                        burstShots = 0;
                    }
                } else {
                    a->flags &= ~kAnimPlaying;
                    a->blendDelta = -4.0f;
                }
            }
        } else {
            const auto crossed = [&](float time) {
                return Playing(*a) && a->currentTime > time && (a->currentTime - a->timeStep) <= time && firingCommand();
            };
            if (crossed(fire)) {
                firing |= 1;
                hasFiredGun = true;
                if (burstShots > 0) {
                    --burstShots;
                }
            }
            if (info.Has(weapon_flag::TwinPistol) && !(ped.physics.pedFlags[2] & gun_ped_flag::LeftArmBlocked) &&
                crossed(secondFire)) {
                firing |= 2;
                hasFiredGun = true;
                if (burstShots > 0) {
                    --burstShots;
                }
            }
        }
        // 0x62AA48.
        const bool playing = Playing(*a);
        bool stopped = !playing && !(lastCommand == gun_command::Aim && nextCommand <= gun_command::Aim);
        if (stopped && !(a->hierarchy->totalTime > a->currentTime) && a->blendDelta < 0.0f) {
            stopped = false;
        }
        if (stopped) {
            if (lastCommand <= gun_command::Reload && nextCommand <= gun_command::Reload) {
                if (a->blendAmount > 0.0f && !(a->blendDelta < 0.0f) && !reloading) {
                    a->flags |= kAnimPlaying;
                }
            } else if (!info.Has(weapon_flag::Expands)) {
                a->blendDelta = -4.0f;
            } else {
                a->flags |= kAnimPlaying;
                if (a->currentTime <= begin) {
                    a->SetCurrentTime(end);
                }
            }
            if (wantsFire()) {
                lastCommand = nextCommand;
                nextCommand = gun_command::None;
                if (lastCommand == gun_command::FireBurst) {
                    burstShots = static_cast<std::int16_t>(burstLength);
                }
            } else if (lastCommand == gun_command::Aim && nextCommand != gun_command::Aim) {
                lastCommand = gun_command::None;
            }
        } else if (lastCommand == gun_command::Aim && playing) {
            bool hold;
            if (!(a->currentTime < begin) && (a->currentTime - a->timeStep) < begin) {
                hold = true;
            } else {
                hold = !((a->timeStep + a->currentTime) < begin);
            }
            if (hold) {
                a->flags &= ~kAnimPlaying;
                a->SetCurrentTime(begin);
            }
        }
        // 0x62AB80: the end of the loop.
        if (a->currentTime > end && (a->currentTime - a->timeStep) <= end) {
            const std::int8_t next = nextCommand;
            if (next == gun_command::Fire || next == gun_command::FireBurst ||
                (lastCommand == gun_command::FireBurst && burstShots > 0 && next != gun_command::Reload)) {
                a->SetCurrentTime(begin);
                if (reloading) {
                    a->flags &= ~kAnimPlaying;
                } else {
                    a->flags |= kAnimPlaying;
                }
                if (next == gun_command::Fire || next == gun_command::FireBurst) {
                    if (next > lastCommand) {
                        lastCommand = next;
                    }
                    if (next == gun_command::FireBurst && burstShots == 0) {
                        burstShots = static_cast<std::int16_t>(burstLength);
                    }
                    nextCommand = gun_command::None;
                }
            } else if (next == gun_command::Aim) {
                a->SetCurrentTime(begin);
                a->flags &= ~kAnimPlaying;
                lastCommand = gun_command::Aim;
                nextCommand = gun_command::None;
            }
        }
        if (a->currentTime > info.breakoutTime && nextCommand == gun_command::EndNow) {
            finished = true;
            a->blendDelta = (a->flags & kAnimDontAddToPartialBlend) ? -1.0f : -4.0f;
        }
    }

    // 0x62AC99: whether the arm can aim at the target.
    skipAim = false;
    if (ped.ik.flags & ped_ik_flag::UseArm) {
        bool dead = false;
        Vector3 aim;
        if (hasTarget) {
            if (target.isPed) {
                aim = host.TargetBonePosition(kBoneSpine1);
                dead = target.health <= 0.0f;
            } else {
                aim = target.position;
            }
        } else if (ped.IsPlayer() && in.camera.cam0Mode == 0x35) {
            const Vector3& p = ped.physics.matrix.position;
            Vector3 source;
            Find3rdPersonCamTargetVector(in.camera, 20.0f, {p.x + 0.0f, p.y + 0.0f, p.z + 0.7f}, source, aim);
        } else {
            aim = targetPosition;
        }
        if (aim.x != 0.0f || aim.y != 0.0f) {
            const Vector3& p = ped.physics.matrix.position;
            Vector3 to{aim.x - p.x, aim.y - p.y, aim.z - p.z};
            Normalise(to);
            float angle = ToFloat(Atan2(-to.x, to.y) - static_cast<double>(ped.physics.currentRotation));
            if (angle > kPi) {
                angle = angle - kTwoPi;
            } else if (angle < -kPi) {
                angle = angle + kTwoPi;
            }
            const float less = static_cast<float>(dead ? 1 : 0) * kSkipAimDead;
            if (angle > kSkipAimLeft - less || angle < kSkipAimRight + less) {
                skipAim = true;
            }
            if (dead) {
                const Vector3& up = ped.physics.matrix.up;
                if (((to.y * up.y + to.z * up.z) + to.x * up.x) < -0.8f) {
                    skipAim = true;
                }
            }
        }
        if (!ped.Ducking() && (ped.physics.pedFlags[2] & gun_ped_flag::RightArmBlocked) != 0) {
            skipAim = true;
        }
    }
    if (lastCommand != gun_command::None && lastCommand < gun_command::Reload && !skipAim) {
        AimGun(ped, in, host);
    } else {
        AbortIk(ped, host);
    }
    return leave();
}

PlayerGunOutputs ProcessPlayerGun(UseGunPed& ped, std::unique_ptr<UseGunTask>& task, const PlayerGunInputs& pad,
                                  const UseGunInputs& in, UseGunHost& host) {
    PlayerGunOutputs out;
    PedWeapons& weapons = ped.weapons;
    const Weapon& active = weapons.Active();
    const WeaponInfo* found = in.weaponInfo->Get(active.type, ped.weaponSkill);
    if (!found) {
        return out;
    }
    const WeaponInfo& info = *found;
    out.weaponAccuracy = info.Has(weapon_flag::CanAim) ? 95 : 100;
    // 0x685A9F: a first-person weapon out of its camera: the rocket launchers, the sniper rifle and
    // the camera only keep a gun task passive. Entering the camera (SetNewPlayerWeaponMode,
    // PEDSTATE_SNIPER_MODE) is the host's (FirstPersonModeForWeapon).
    if (info.Has(weapon_flag::FirstPerson) && !pad.onFire && !pad.using1stPersonWeaponMode &&
        (active.type == weapon::RLauncher || active.type == weapon::RLauncherHs || active.type == weapon::SniperRifle ||
         active.type == weapon::Camera)) {
        if (task) {
            task->PlayerPassiveControlGun();
        }
        weapons.playerFlags &= ~4u;
        return out;
    }
    // 0x685BDD / 0x6861A2: melee has its own branch, WEAPON_FIRE_USE (detonator, goggles) another;
    // the fire button's switch (0x6862CD, table 0x6872B0) sends instant hit and area effect to
    // the gun task (0x6862D4), projectiles to 0x686492 and the camera to 0x6866F4.
    const bool camera = info.fire == WeaponFire::Camera;
    if (info.fire == WeaponFire::Melee) {
        // The target button's part of ProcessPlayerWeapon (0x686897) for a melee weapon, with
        // the mouse (m_bUseMouse3rdPerson) and no lock-on target (m_pTargetedObject is not
        // ported); the fight task itself is the host's (CTaskSimpleFight, Fight.h). The sprint
        // test (m_nMoveState == SPRINT && m_nWeaponFire) is false for melee. Bug 264: the
        // fist and the brass knuckles (CANAIM) select the ped under the mouse, whose health
        // triangle DrawTriangleForMouseRecruitPed draws.
        const bool freeAiming = (weapons.playerFlags & 8) != 0;
        if (!pad.padTarget || weapons.chosenWeapon != weapons.activeSlot || pad.using1stPersonWeaponMode) {
            // 0x686F56 with (!target && !attached) || !chosen || sprint || !Using1stPersonWeaponMode,
            // which holds for every melee weapon (none has a first-person camera): ClearWeaponTarget,
            // Clear3rdPersonMouseTarget, m_bFreeAiming = 0. The fight task's ControlFight(15 or 16)
            // while free aiming is not ported here (docs/notes/mouse-target.ru.md).
            out.mouseTargetCleared = true;
            out.clear3rdPersonMouseTarget = true;
            weapons.playerFlags &= ~8u;
        } else if (!info.Has(weapon_flag::CanAim) || freeAiming) {
            // 0x686CC0: the shift buttons only steer without the mouse.
            if (!info.Has(weapon_flag::OnlyFreeAim) || freeAiming) {
                out.computeMouseTarget = freeAiming; // Compute3rdPersonMouseTarget(false)
            } else {
                weapons.playerFlags |= 8;
            }
        } else {
            // 0x686C3E..: CANAIM without free aiming: the mouse clears the lock-on target, and
            // without one m_bFreeAiming is set; the next frame computes the mouse target.
            out.mouseTargetCleared = true;
            weapons.playerFlags |= 8;
        }
        // No target and a melee weapon: lookAtTarget, so no MODE_AIMWEAPON.
        weapons.playerFlags &= ~4u;
        return out;
    }
    if (info.fire != WeaponFire::InstantHit && info.fire != WeaponFire::AreaEffect && !camera) {
        return out; // thrown weapons, rockets and goggles: not ported
    }
    const bool sprinting = ped.physics.moveState == 7;
    const bool chosen = weapons.chosenWeapon == weapons.activeSlot;
    const auto freeAiming = [&] { return (weapons.playerFlags & 8) != 0; };

    // 0x68628D: the fire button.
    if (camera && pad.padWeapon && !sprinting && chosen) {
        // 0x6866F4: only in MODE_CAMERA (0x2E), and only once m_nTimeForNextShot has passed
        // (JBE: the time must be above it).
        if (pad.activeCameraMode == 0x2E && pad.timeInMilliseconds > active.timeForNextShot) {
            out.cameraFire = true;
            // 0x68674C: operator*(CMatrix, CVector) (0x59C890) with (0, 0, 0.6) (0x3F19999A).
            out.cameraFireOrigin = TransformPoint(ped.physics.matrix, {0.0f, 0.0f, Bits(0x3F19999A)});
        }
    } else if (pad.padWeapon && !sprinting && chosen) {
        std::int8_t command = gun_command::Fire;
        bool act = true;
        if (pad.requirePistolWhip) {
            command = gun_command::PistolWhip;
        } else if (active.state == WeaponState::Reloading) {
            if (pad.padTarget || freeAiming()) {
                command = gun_command::Aim;
            } else {
                act = false;
            }
        }
        if (act) {
            if (!task && !pad.otherAttackTask) {
                task = std::make_unique<UseGunTask>(nullptr, Vector3{}, command, std::uint16_t{1}, false);
                out.createTask = true;
                out.createCommand = command;
                weapons.attackButtonCounter = 0.0f;
            } else if (!task) {
                out.abortOtherAttackTask = true;
            } else {
                task->ControlGun(ped, host, nullptr, command);
            }
            if (!pad.padTarget) {
                out.lookPitchSet = true;
                out.lookPitch = active.type == weapon::Extinguisher ? -Bits(0xBEB2B8C2) : 0.0f; // 0x8D610C
                ped.lookPitch = out.lookPitch;
            }
        }
    }

    // 0x6860B4: the weapon reloads.
    if (active.state == WeaponState::Reloading && info.Has(weapon_flag::Reload)) {
        if (task) {
            task->ControlGun(ped, host, nullptr, gun_command::Reload);
        } else if (ped.Ducking()) {
            // CWeaponInfo::GetCrouchReloadAnimationID (0x685700).
            const std::int32_t id = info.Has(weapon_flag::CrouchFire) ? gun_anim::CrouchReload : 0;
            if (id != 0 && host.HasDuckTask() && !host.DuckInUseByOtherTasks() &&
                !RpAnimBlendClumpGetAssociation(ped.clump, id)) {
                in.anims->BlendAnimation(ped.clump, info.animGroup, id, 4.0f);
            }
        } else if (!RpAnimBlendClumpGetAssociation(ped.clump, gun_anim::Reload)) {
            in.anims->BlendAnimation(ped.clump, info.animGroup, gun_anim::Reload, 4.0f);
        }
    }

    // 0x686897: the target button.
    if (pad.padTarget && chosen && !sprinting && !pad.using1stPersonWeaponMode) {
        if (info.Has(weapon_flag::CanAim) && !freeAiming()) {
            // No lock-on with the mouse: ClearWeaponTarget, then free aiming.
            out.mouseTargetCleared = true;
            weapons.playerFlags |= 8;
        } else if (info.Has(weapon_flag::OnlyFreeAim) && !freeAiming()) {
            weapons.playerFlags |= 8;
        } else if (freeAiming()) {
            out.computeMouseTarget = true;
        }
        out.setAimWeaponMode = true;
        const Matrix& m = ped.physics.matrix;
        const float lift = ToFloat(std::sin(static_cast<double>(ped.lookPitch)) + static_cast<double>(m.forward.z));
        out.aimingCoors = {m.forward.x * 5.0f + m.position.x, m.forward.y * 5.0f + m.position.y,
                           lift * 5.0f + m.position.z};
        if (!task && !pad.otherAttackTask) {
            task = std::make_unique<UseGunTask>(nullptr, Vector3{}, gun_command::Aim, std::uint16_t{1}, false);
            out.createTask = true;
            out.createCommand = gun_command::Aim;
        } else if (task) {
            task->ControlGun(ped, host, nullptr, gun_command::Aim);
        }
    } else if ((pad.padTarget || pad.attached) && chosen && !sprinting && pad.using1stPersonWeaponMode) {
        // 0x686EBC: in a first-person weapon camera the gun task aims (the camera points the ped).
        if (!task && !pad.otherAttackTask) {
            task = std::make_unique<UseGunTask>(nullptr, Vector3{}, gun_command::Aim, std::uint16_t{1}, false);
            out.createTask = true;
            out.createCommand = gun_command::Aim;
        } else if (task) {
            task->ControlGun(ped, host, nullptr, gun_command::Aim);
        }
    } else {
        // 0x686F56.
        if (task) {
            const float upDown = static_cast<float>(pad.padWalkUpDown);
            const float leftRight = static_cast<float>(pad.padWalkLeftRight);
            if (!pad.padWeaponNoPed && (upDown > 50.0f || upDown < -50.0f || leftRight > 50.0f || leftRight < -50.0f)) {
                task->ControlGun(ped, host, nullptr, gun_command::EndNow);
            } else {
                task->PlayerPassiveControlGun();
            }
            if (!info.Has(weapon_flag::AimWithArm) && pad.activeCameraMode == 4) {
                ped.physics.aimingRotation = ToFloat(Atan2(-pad.activeCameraFront.x, pad.activeCameraFront.y));
            }
            if (freeAiming()) {
                task->AbortIk(ped, host);
            }
        }
        out.mouseTargetCleared = true;
        out.clear3rdPersonMouseTarget = true;
        weapons.playerFlags &= ~8u;
    }
    // m_bHaveTargetSelected (bit 2) follows m_pTargetedObject: none here.
    weapons.playerFlags &= ~4u;
    return out;
}

ZeldaWeaponOutputs PlayerControlZeldaWeapon(const UseGunTask* task, const PadInput& pad, const ZeldaWeaponInputs& in) {
    ZeldaWeaponOutputs out;
    if (!task || in.attached) {
        return out; // 0x687C39 / 0x687C47
    }
    if (in.use2PlayerControls) {
        out.twoPlayerNotPorted = true;
        return out;
    }
    float upDown = 0.0f;
    float leftRight = 0.0f;
    const bool firstPerson = task->weaponInfo && task->weaponInfo->Has(weapon_flag::FirstPerson);
    if (!firstPerson) {
        upDown = static_cast<float>(pad.GetPedWalkUpDown());
        leftRight = static_cast<float>(pad.GetPedWalkLeftRight());
    } else if (in.using1stPersonWeaponMode) {
        upDown = static_cast<float>(pad.GetPedWalkUpDown(in.attached, in.mouseOrB73403));
        leftRight = static_cast<float>(pad.GetPedWalkLeftRight(in.attached, in.mouseOrB73403));
    }
    // 0x687CF8: * 1/128 (0x858B88), exact for the stick's integers.
    float x = leftRight * 0.0078125f;
    float y = upDown * 0.0078125f;
    // 0x687EB1: FSQRT of the sum under PC 24; above 1.0 (0x858624) both are scaled by 1/length.
    const float length = std::sqrt(x * x + y * y);
    if (length > 1.0f) {
        const float scale = 1.0f / length;
        x = x * scale;
        y = scale * y;
    }
    out.ran = true;
    out.moveX = x;
    out.moveY = y;
    out.duckRequested = pad.DuckJustDown() && in.canDuck; // 0x687EFC
    return out;
}

}
