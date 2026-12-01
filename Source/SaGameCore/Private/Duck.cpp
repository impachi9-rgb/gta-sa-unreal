#include "Duck.h"
#include <algorithm>
#include <bit>
#include <cmath>

namespace sa {
namespace {
constexpr std::uint32_t kDucking = 0x4000000;
struct Callback {
    DuckTask* task;
    void operator()(AnimBlendAssociation& a) const { task->DeleteDuckAnim(a); }
};
bool Visible(const AnimBlendAssociation* a) { return a && a->blendAmount > 0.f && a->blendDelta >= 0.f; }
void ClearCallback(AnimBlendAssociation* a) {
    if (a)
        a->SetFinishCallback(nullptr);
}
} // namespace
DuckTask::DuckTask(std::uint8_t type, std::uint16_t duration, std::int16_t whizzing, std::uint32_t now)
    : startTime(now), length(duration), shotWhizzing(whizzing), controlType(type) {}
DuckTask::~DuckTask() {
    ClearCallback(duckAnim);
    if (Visible(duckAnim) && duckAnim->HasFlag(kAnimPartial))
        duckAnim->blendDelta = -8.f;
    ClearCallback(moveAnim);
    if (Visible(moveAnim))
        moveAnim->blendDelta = -8.f;
}
bool DuckTask::IsTaskInUseByOtherTasks() const {
    return !(moveX == 0.f && moveY == 0.f && duckAnim && !(duckAnim->blendAmount < 1.f) && !aborting &&
             shotWhizzing <= 0);
}
bool DuckTask::StopFireGun() const {
    return !(moveX == 0.f && duckAnim && !(duckAnim->blendAmount < 1.f) && !aborting && shotWhizzing <= 0);
}
bool DuckTask::CanPedDuck(const UseGunPed& ped, const WeaponInfo& info) {
    if (ped.IsPlayer() && ped.physics.moveState >= 6)
        return false;
    return info.fire == WeaponFire::Melee || static_cast<int>(info.fire) == 5 || ped.weapons.Active().type == 41 ||
           info.Has(0x2000);
}
void DuckTask::ForceStopMove() {
    inControl = true;
    moveY = 0.f;
}
void DuckTask::StartCountDown(std::uint8_t frames, bool keepSmaller) {
    if (!keepSmaller || countDown >= frames)
        countDown = frames;
}
void DuckTask::SetDuckTimer(std::uint16_t duration, std::uint32_t now) {
    if (controlType != 4) {
        startTime = now;
        length = duration;
    }
}
bool DuckTask::SetControlType(std::uint8_t type, std::uint32_t now) {
    if (finished || aborting)
        return false;
    if (type == 4)
        length = 0;
    controlType = type;
    startTime = now;
    inControl = true;
    return true;
}
void DuckTask::RestartTask(UseGunPed& ped, std::uint32_t now, DuckHost& host) {
    if (needDuckFlag) {
        ped.physics.pedFlags[0] |= kDucking;
        needDuckFlag = false;
    }
    startTime = now;
    if (shotWhizzing > -1) {
        const float r = static_cast<float>(host.Random() & 65535) * .000030517578125f;
        shotWhizzing = static_cast<std::int16_t>(1000 - static_cast<int>((r * -1500.f)));
    }
}
void DuckTask::AbortBecauseOfOtherDuck() {
    ClearCallback(duckAnim);
    duckAnim = nullptr;
    if (moveAnim) {
        moveAnim->blendDelta = -8.f;
        ClearCallback(moveAnim);
        moveAnim = nullptr;
    }
    needDuckFlag = finished = true;
}
void DuckTask::ControlDuckMove(float x, float y, float step) {
    inControl = true;
    if (moveX == 1.f || moveX == -1.f)
        return;
    const float amount = step * .07f;
    const float delta = y - moveY;
    if (delta > amount)
        moveY += amount;
    else if (delta < -amount)
        moveY -= amount;
    else
        moveY = y;
    if (std::fabs(y) <= .1f && std::fabs(x) > .9f) {
        moveY = 0.f;
        moveX = x > 0.f ? 1.f : -1.f;
    }
}
void DuckTask::DeleteDuckAnim(AnimBlendAssociation& a) {
    switch (a.animId) {
    case 0x37:
    case 0x8D:
        duckAnim = nullptr;
        if (!moveAnim || !aborting)
            finished = true;
        break;
    case 0x39:
    case 0x3B:
        moveX = 0.f;
        [[fallthrough]];
    case 0x38:
    case 0x3A:
        moveAnim = nullptr;
        if (aborting)
            finished = true;
        break;
    }
}
bool DuckTask::MakeAbortable(UseGunPed& ped, const DuckInputs& in, DuckHost& host, int priority,
                             const DuckAbortEvent* event) {
    if (priority == 2) {
        if (duckAnim) {
            if (duckAnim->HasFlag(kAnimPartial))
                duckAnim->blendDelta = -1000.f;
            else
                in.anims->BlendAnimation(ped.clump, ped.animGroup, 3, 1000.f);
            ClearCallback(duckAnim);
            duckAnim = nullptr;
        }
        if (moveAnim) {
            moveAnim->blendDelta = -1000.f;
            ClearCallback(moveAnim);
            moveAnim = nullptr;
        }
        ped.physics.pedFlags[0] &= ~kDucking;
        needDuckFlag = true;
        return true;
    }
    if (priority == 1 && shotWhizzing > -1 && event && event->type == 49 && event->taskId == 0x137 &&
        event->affectsPed) {
        ped.physics.pedFlags[0] &= ~kDucking;
        needDuckFlag = true;
        return true;
    }
    if (moveAnim && (moveAnim->animId == 0x39 || moveAnim->animId == 0x3B))
        return false;
    const float fade = priority == 1 ? -8.f : -4.f;
    if (duckAnim) {
        if (Visible(duckAnim)) {
            if (duckAnim->HasFlag(kAnimPartial))
                duckAnim->blendDelta = fade;
            in.anims->BlendAnimation(ped.clump, ped.animGroup, 3, -fade);
            ped.swimmingMoveState = 1;
        }
        if (priority == 1) {
            ClearCallback(duckAnim);
            duckAnim = nullptr;
        }
    }
    if (moveAnim) {
        if (Visible(moveAnim) && (priority == 1 || moveAnim->animId == 0x38 || moveAnim->animId == 0x3A)) {
            moveAnim->blendDelta = fade;
            moveAnim->flags &= ~kAnimPlaying;
        }
        if (priority == 1) {
            ClearCallback(moveAnim);
            moveAnim = nullptr;
        }
    }
    host.ClearGunAnimation();
    if (priority == 1) {
        finished = true;
        ped.physics.pedFlags[0] &= ~kDucking;
        needDuckFlag = true;
        return true;
    }
    aborting = true;
    return false;
}
void DuckTask::SetMoveAnim(UseGunPed& ped, const DuckInputs& in) {
    if (moveX != 0.f) { // The x87 parity test also takes this branch for unordered X.
        if (moveAnim && moveAnim->animId != 0x38 && moveAnim->animId != 0x3A)
            return;
        ClearCallback(moveAnim);
        moveAnim = in.anims->BlendAnimation(ped.clump, 0, moveX > 0.f ? 0x3B : 0x39, 8.f);
        moveAnim->SetFinishCallback(Callback{this});
    } else if (moveY > 0.f) {
        if (!moveAnim || moveAnim->animId == 0x38) {
            ClearCallback(moveAnim);
            moveAnim = in.anims->BlendAnimation(ped.clump, 0, 0x3A, 8.f);
            moveAnim->SetDeleteCallback(Callback{this});
        }
        moveAnim->speed = std::max(moveY, .6f);
    } else if (moveY < 0.f) {
        if (!moveAnim || moveAnim->animId == 0x3A) {
            ClearCallback(moveAnim);
            moveAnim = in.anims->BlendAnimation(ped.clump, 0, 0x38, 8.f);
            moveAnim->SetDeleteCallback(Callback{this});
        }
        moveAnim->speed = std::max(-moveY, .6f);
    } else if (moveAnim && (moveAnim->animId == 0x38 || moveAnim->animId == 0x3A)) {
        moveAnim->flags &= ~kAnimPlaying;
        moveAnim->blendDelta = -4.f;
    }
}
bool DuckTask::ProcessPed(UseGunPed& ped, const DuckInputs& in, DuckHost& host) {
    if (finished || ped.physics.health < 1.f) {
        if (!aborting)
            MakeAbortable(ped, in, host, 1);
        if (!needDuckFlag)
            ped.physics.pedFlags[0] &= ~kDucking;
        return true;
    }
    if (needDuckFlag) {
        if (in.secondaryDuck == this && in.primaryDuck)
            in.primaryDuck->AbortBecauseOfOtherDuck();
        else if (in.primaryDuck == this && in.secondaryDuck) {
            MakeAbortable(ped, in, host, 1);
            return false;
        }
        host.ClearGunAnimation();
        ped.physics.pedFlags[0] |= kDucking;
        needDuckFlag = false;
    } else if (!(ped.physics.pedFlags[0] & kDucking))
        finished = true;
    if (aborting)
        return false;
    if (!inControl) {
        const auto previous = countDown;
        --countDown;
        if (previous == 0 && MakeAbortable(ped, in, host, 1)) {
            if (!needDuckFlag)
                ped.physics.pedFlags[0] &= ~kDucking;
            return true;
        }
        return false;
    }
    countDown = 4;
    if (length > 0 && in.timeMs > startTime + length)
        MakeAbortable(ped, in, host, 0);
    if (shotWhizzing > 0) {
        const auto elapsed = static_cast<std::int32_t>((in.timeStep * .02f) * 1000.f);
        // 0x6944DF reads length (+0C), not the old whizzing counter (+0E).
        shotWhizzing = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(length - elapsed));
    }
    if (!duckAnim) {
        if (auto* tired = RpAnimBlendClumpGetAssociation(ped.clump, 10))
            tired->blendDelta = -2.f;
        const int id = controlType == 0 ? 0x8D : 0x37, other = controlType == 0 ? 0x37 : 0x8D;
        duckAnim = in.anims->BlendAnimation(ped.clump, 0, id, 4.f);
        duckAnim->SetDeleteCallback(Callback{this});
        auto* old = RpAnimBlendClumpGetAssociation(ped.clump, other);
        if (Visible(old)) {
            if (old->HasFlag(kAnimPartial))
                old->blendDelta = -4.f;
            else
                in.anims->BlendAnimation(ped.clump, 0, 3, 4.f);
        }
    } else if (duckAnim->blendAmount > .99f && (controlType == 2 || controlType == 4))
        SetMoveAnim(ped, in);
    if (controlType == 2)
        inControl = false;
    return false;
}
void SetSecondaryDuck(UseGunPed& ped, std::unique_ptr<DuckTask>& task, const DuckInputs& in, DuckHost& host,
                      std::uint16_t length) {
    if (task && task->controlType == 4)
        return;
    task = std::make_unique<DuckTask>(std::uint8_t{2}, length, std::int16_t{-1}, in.timeMs);
    host.ClearGunAnimation();
    auto initial = in;
    initial.secondaryDuck = task.get();
    task->ProcessPed(ped, initial, host);
}
void ClearSecondaryDuck(UseGunPed& ped, std::unique_ptr<DuckTask>& task, const DuckInputs& in, DuckHost& host) {
    if (!task)
        return;
    task->MakeAbortable(ped, in, host, 0);
    if (ped.weapons.hasPlayerData)
        ped.moveBlendRatio = 0.f;
    else
        ped.physics.moveState = 1;
    host.ClearGunAnimation();
}
void PlayerControlDucked(UseGunPed& ped, std::unique_ptr<DuckTask>& task, UseGunTask* gun, const PadInput& pad,
                         const PlayerControlInputs& control, const DuckInputs& in, DuckHost& host) {
    if (!task || task->finished || task->aborting)
        return;
    const float x = static_cast<float>(pad.GetPedWalkLeftRight()) * (1.f / 128.f);
    const float y = static_cast<float>(pad.GetPedWalkUpDown()) * (1.f / 128.f);
    float length = std::sqrt(x * x + y * y);
    if (control.attached)
        length = 0.f;
    else if (length > 1.f)
        length = 1.f;
    const auto* info = in.weapons->Get(ped.weapons.Active().type, ped.weaponSkill);
    if (pad.DuckJustDown() || pad.GetSprint() || pad.JumpJustDown() || pad.ExitVehicleJustDown() || !info ||
        !DuckTask::CanPedDuck(ped, *info)) {
        ClearSecondaryDuck(ped, task, in, host);
        if (gun && gun->weaponInfo && !gun->weaponInfo->Has(weapon_flag::AimWithArm)) {
            if (length > .5f) {
                in.anims->BlendAnimation(ped.clump, 0, 0x32, 4.f)->flags |= kAnimPlaying;
                ped.moveBlendRatio = 1.f;
                gun->ControlGunMove(1.f, 0.f, in.timeStep);
            }
        } else if (length > .5f) {
            const bool sprint = pad.GetSprint();
            in.anims->BlendAnimation(ped.clump, ped.animGroup, sprint ? 1 : 0, 4.f)->flags |= kAnimPlaying;
            ped.moveBlendRatio = 1.5f;
            ped.physics.moveState = ped.swimmingMoveState = sprint ? 6 : 4;
        }
        return;
    }
    const auto* standard = in.weapons->Get(ped.weapons.Active().type, 1);
    if (pad.GetTarget() && standard && standard->fire != WeaponFire::Melee) {
        task->ControlDuckMove(x, y, in.timeStep);
        ped.moveBlendRatio = 0.f;
    } else {
        if (length > 0.f) {
            ped.physics.aimingRotation =
                LimitRadianAngle(GetRadianAngleBetweenPoints(0.f, 0.f, -x, y) - control.cameraOrientation);
        }
        ped.moveBlendRatio = length;
        task->ControlDuckMove(0.f, -length, in.timeStep);
    }
}
} // namespace sa
