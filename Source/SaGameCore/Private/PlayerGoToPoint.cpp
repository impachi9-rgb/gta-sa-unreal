#include "PlayerGoToPoint.h"

#include <cmath>

// Ported from the gta_sa.exe 1.0 US disassembly; float operations round like x87 with the
// precision control at 24 bits, comparisons keep the x87 branch of the original.
namespace sa {

GoToPointTask GoToPointTask::Make(PedMoveState moveState, const Vector3& target, float radius,
                                  bool moveTowardsTargetPoint, bool mustOvershoot) {
    GoToPointTask task;
    task.moveState = moveState;
    task.target = target;
    task.radius = radius;
    task.ikFlags = 0;
    task.flags = static_cast<std::uint8_t>((moveTowardsTargetPoint ? 1 : 0) | (mustOvershoot ? 8 : 0));
    return task;
}

void GoToPointTask::UpdatePoint(const Vector3& point, float newRadius, bool force) {
    // 0x645700: CVector inequality (0x509760), then the radius.
    if (!force && target.x == point.x && target.y == point.y && target.z == point.z && radius == newRadius) {
        return;
    }
    target = point;
    radius = newRadius;
    ikFlags = static_cast<std::uint8_t>((ikFlags & 0xF0) | 0x20);
}

bool HasCircledTarget(GoToPointTask& task, const GoToPointPed& ped) {
    const Vector3& p = ped.position;
    if (!ped.ignoreHeightCheck && !(std::fabs(p.z - task.target.z) < 2.0f)) { // 0x667A4E, 0x858CA0
        return false;
    }
    if (p.x < task.target.x) {
        task.ikFlags |= 1;
    } else if (p.x > task.target.x) {
        task.ikFlags |= 2;
    }
    if (p.y < task.target.y) {
        task.ikFlags |= 4;
    } else if (p.y > task.target.y) {
        task.ikFlags |= 8;
    }
    return (task.ikFlags & 0xF) == 0xF;
}

void SetPlayerMoveBlendRatio(PlayerControl& player, const Vector3* target, const Vector3& position,
                             const PadInput& pad, const PlayerControlInputs& in, PlayerMoveAnims& anims,
                             PlayerControlOutputs& out) {
    PlayerPedState& s = player.State();
    if (target) {
        const float dx = target->x - position.x;
        const float dy = target->y - position.y;
        s.moveBlendRatio = std::sqrt(dy * dy + dx * dx) * 2.0f; // FADD ST0,ST0 (0x60C55A)
        if (!(s.moveBlendRatio <= 2.0f)) {                       // TEST AH,0x41 (0x60C570)
            s.moveBlendRatio = 2.0f;
        }
    } else {
        switch (s.moveState) {
        case PedMoveState::Walk: s.moveBlendRatio = 1.0f; break;
        case PedMoveState::Run: s.moveBlendRatio = 1.8f; break;    // 0x3FE66666
        case PedMoveState::Sprint: s.moveBlendRatio = 2.5f; break; // 0x40200000
        default: s.moveBlendRatio = 0.0f; break;
        }
    }
    player.SetRealMoveAnim(pad, in, anims, out);
}

bool ProcessPlayerGoToPoint(PlayerControl& player, GoToPointTask& task, const GoToPointPed& ped,
                            const PadInput& pad, const PlayerControlInputs& in, PlayerMoveAnims& anims,
                            PlayerControlOutputs& out) {
    PlayerPedState& s = player.State();
    if (HasCircledTarget(task, ped) && (task.flags & 0x10) == 0) { // 0x66D72C
        task.flags |= 4;
        return true;
    }
    const Vector3& p = ped.position;
    const float dx = task.target.x - p.x;
    const float dy = task.target.y - p.y;
    const float dz = std::fabs(p.z - task.target.z);
    const float distanceSquared = dy * dy + dx * dx;
    // CVector2D::Normalise (0x44E480): x becomes 1 when the length is not positive.
    float nx = dx, ny = dy;
    {
        const float lengthSquared = nx * nx + ny * ny;
        if (lengthSquared > 0.0f) {
            const float inverse = 1.0f / std::sqrt(lengthSquared);
            nx = inverse * nx;
            ny = inverse * ny;
        } else {
            nx = 1.0f;
        }
    }
    // Not ducking (GetTaskDuck is null): the player branch (0x66D885).
    s.moveState = task.moveState;
    if (pad.disablePlayerControls != 0) {
        SetPlayerMoveBlendRatio(player, nullptr, p, pad, in, anims, out);
        player.SetRealMoveAnim(pad, in, anims, out);
    } else {
        bool sprint = false;
        if (!in.heavyWeapon && !in.holdingEntityWithAnim && !s.sprintDisabled && !in.surfaceCantSprint
            && !in.runAnimIsSprintAnim) {
            sprint = !(player.ControlButtonSprint(pad, in, SprintType::Ground) < 1.0f); // 0x66D97F
        }
        if (sprint) {
            s.moveState = PedMoveState::Sprint;
        } else if (s.moveState == PedMoveState::Sprint) {
            s.moveState = PedMoveState::Run;
        }
        SetPlayerMoveBlendRatio(player, (task.flags & 1) ? &task.target : nullptr, p, pad, in, anims, out);
        player.SetRealMoveAnim(pad, in, anims, out);
    }
    // 0x66D9DF: inside the radius, and (with flag 8) past the target since the last frame.
    const bool inside = distanceSquared < task.radius * task.radius;
    const float passed = dy * (task.target.y - task.lastPosition.y) + dx * (task.target.x - task.lastPosition.x);
    const bool overshot = passed < 0.0f;
    task.lastPosition = p;
    std::uint8_t flags = task.flags;
    if (inside && (flags & 0x10) == 0 && (ped.ignoreHeightCheck || dz < 2.0f) && ((flags & 8) == 0 || overshot)) {
        task.flags = static_cast<std::uint8_t>(flags | 4);
        return true;
    }
    flags = task.flags;
    if ((flags & 8) == 0) {
        // 0x66DA98: the next step's position (CTimer::ms_fTimeStep times the move speed) is at
        // or past the target.
        const float nextX = in.timeStep * ped.moveSpeedX + p.x;
        const float nextY = in.timeStep * ped.moveSpeedY + p.y;
        const float ahead = dy * (task.target.y - nextY) + dx * (task.target.x - nextX);
        if (ahead <= 0.0f && (flags & 0x10) == 0) { // TEST AH,0x41 / JP: less or equal
            task.flags = static_cast<std::uint8_t>(flags | 4);
            return true;
        }
    }
    if ((flags & 2) != 0) {
        return true; // 0x66DAE7: stopped, CTaskSimpleGoTo::QuitIK
    }
    s.aimingRotation = LimitRadianAngle(GetRadianAngleBetweenPoints(nx, ny, 0.0f, 0.0f)); // 0x66DAFA
    // 0x66DB16: the IK (CTaskSimpleGoTo::SetUpIK) is not ported; its flags are kept.
    task.ikFlags &= static_cast<std::uint8_t>(~0x20);
    task.flags &= static_cast<std::uint8_t>(~0x10);
    return false;
}

}
