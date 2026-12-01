#include "PlayerControl.h"

#include <cmath>

// CPlayerPed::SetRealMoveAnim (0x60A9C0 .. 0x60B45B, with the Hoodlum stub at 0x409B28),
// ported from the gta_sa.exe 1.0 US disassembly. gta-reversed afbc26d7 only calls the
// original here. Comments give the address of each branch.
namespace sa {

void PlayerControl::SetRealMoveAnim(const PadInput& pad, const PlayerControlInputs& in,
    PlayerMoveAnims& anims, PlayerControlOutputs& out) {
    using namespace move_anim;
    using AA = AnimAssociationState;
    auto& s = state_;
    AA* walk = anims.GetAssociation(Walk);
    AA* run = anims.GetAssociation(Run);
    AA* sprint = anims.GetAssociation(Sprint);
    AA* walkStart = anims.GetAssociation(WalkStart);
    AA* idle = anims.GetAssociation(Idle);
    AA* runStop = anims.GetAssociation(RunStop);
    AA* runStopR = anims.GetAssociation(RunStopR);
    AA* turnL = anims.GetAssociation(TurnL);
    AA* turnR = anims.GetAssociation(TurnR);
    AA* idleTired = anims.GetAssociation(IdleTired);
    const auto playing = [](const AA* a) { return a && (a->flags & anim_flag::Playing); };

    if (s.resetWalkAnims) { // 0x60AA62
        if (walk) {
            anims.SetCurrentTime(*walk, 0.f);
        }
        if (run) {
            anims.SetCurrentTime(*run, 0.f);
        }
        if (sprint) {
            anims.SetCurrentTime(*sprint, 0.f);
        }
        s.resetWalkAnims = false;
    }

    if (playing(runStop) || playing(runStopR)) { // 0x60AAAF: a run-stop is playing
        s.moveState = PedMoveState::Run;
        if (runStop && !(runStop->flags & anim_flag::Playing) && runStop->totalTime > runStop->currentTime) {
            runStop->flags |= anim_flag::Playing;
        }
    } else if ((runStop && runStop->blendDelta >= 0.f) || (runStopR && runStopR->blendDelta >= 0.f)) {
        AA* stop = runStop ? runStop : runStopR; // 0x60AB2B: the run-stop has finished
        stop->flags |= anim_flag::BlendAutoRemove;
        stop->blendAmount = 1.f;
        stop->blendDelta = -8.f;
        RestoreHeadingRate(in.statsHeadingChangeRate);
        if (!idle) {
            idle = anims.BlendAnimation(in.animGroup, Idle, 8.f);
        }
        idle->blendAmount = 0.f;
        idle->blendDelta = 8.f;
    } else if (s.moveBlendRatio == 0.f && !sprint) { // 0x60AB8D: standing
        if (pad.GetForceCameraBehindPlayer() && pad.AimWeaponLeftRight() != 0 && in.cameraMode == 4) {
            const bool left = static_cast<float>(pad.AimWeaponLeftRight()) < 0.f; // 0x60AC14
            AA* turn = left ? turnL : turnR;
            if (!turn || turn->blendDelta < 0.f || (turn->blendAmount < 1.f && turn->blendDelta <= 0.f)) {
                turn = anims.BlendAnimation(GroupDefault, left ? TurnL : TurnR, 16.f);
            }
            const float aim = std::fabs(static_cast<float>(pad.AimWeaponLeftRight()));
            turn->speed = aim * 1.f * 0.0078125f; // 0x8D24EC is 1.0
            if (idle && !(idle->blendAmount > 0.01f)) {
                anims.DeleteAssociation(*idle);
            }
        } else if (!idle) { // 0x60AD2E
            anims.BlendAnimation(in.animGroup, Idle, 4.f);
        }
        if (s.timeCanRun < 0.f && !in.taskFighting && !in.taskUseGun && !in.taskDuck && !in.taskThrow
            && !in.taskJetPack && !in.buildingWithinHalfMetre) { // 0x60AD50: tired
            if (!idleTired) {
                AA* tired = in.defaultPlayerMotionGroup == MotionGroupFat
                    ? anims.BlendAnimation(GroupFatTired, IdleTired, 4.f)
                    : anims.BlendAnimation(GroupDefault, IdleTired, 4.f);
                tired->flags |= anim_flag::Playing;
            }
        } else if (idleTired && idleTired->blendAmount > 0.f && idleTired->blendDelta >= 0.f) { // 0x60AE6D
            idleTired->flags &= static_cast<std::uint16_t>(~anim_flag::Playing);
            idleTired->blendDelta = -2.f;
        }
        s.moveState = PedMoveState::Still;
    } else { // 0x60AEAF: moving
        if (idle) {
            if (!walkStart) {
                walkStart = anims.AddAnimation(in.animGroup, WalkStart);
            } else {
                walkStart->blendAmount = 1.f;
                walkStart->blendDelta = 0.f;
            }
            if (walk) {
                anims.SetCurrentTime(*walk, 0.f);
            }
            if (run) {
                anims.SetCurrentTime(*run, 0.f);
            }
            anims.DeleteAssociation(*idle);
            if (idleTired) {
                idleTired->blendDelta = -4.f;
            }
            if (sprint) {
                anims.DeleteAssociation(*sprint);
            }
            sprint = nullptr;
            s.moveState = PedMoveState::Walk;
        }
        if (runStop) { // 0x60AF45
            anims.DeleteAssociation(*runStop);
            RestoreHeadingRate(in.statsHeadingChangeRate);
        }
        if (runStopR) {
            anims.DeleteAssociation(*runStopR);
            RestoreHeadingRate(in.statsHeadingChangeRate);
        }
        if (turnL) {
            anims.DeleteAssociation(*turnL);
        }
        if (turnR) {
            anims.DeleteAssociation(*turnR);
        }
        if (!walk) {
            walk = anims.AddAnimation(in.animGroup, Walk);
            walk->blendAmount = 0.f;
        }
        if (!run) {
            run = anims.AddAnimation(in.animGroup, Run);
            run->blendAmount = 0.f;
        }
        if (walkStart && (!(walkStart->flags & anim_flag::Playing)
            || walkStart->totalTime <= walkStart->timeStep + walkStart->currentTime)) { // 0x60AFED
            anims.DeleteAssociation(*walkStart);
            walk->flags |= anim_flag::Playing;
            run->flags |= anim_flag::Playing;
            walkStart = nullptr;
        }
        if (s.moveState == PedMoveState::Sprint && walkStart) { // 0x60B036
            s.moveState = PedMoveState::Still;
        }

        if (sprint && (s.moveState != PedMoveState::Sprint || s.moveBlendRatio < 0.4f)) { // 0x60B081
            if (sprint->blendAmount == 0.f) {
                sprint->flags |= anim_flag::BlendAutoRemove;
                sprint->blendDelta = -1000.f;
            } else if (sprint->blendDelta < 0.f && sprint->blendAmount < 0.8f) {
                if (s.moveBlendRatio < 1.f) {
                    sprint->blendDelta = -8.f;
                    run->blendDelta = 8.f;
                }
            } else if (s.moveBlendRatio < 0.4f) { // 0x60B108: stop from a sprint
                AA* stop = sprint->currentTime / sprint->totalTime < 0.5
                    ? anims.AddAnimation(GroupDefault, RunStop)
                    : anims.AddAnimation(GroupDefault, RunStopR);
                stop->blendAmount = 1.f;
                anims.SetRestoreHeadingRateOnDelete(*stop);
                s.headingChangeRate = 0.f;
                sprint->flags |= anim_flag::BlendAutoRemove;
                sprint->blendDelta = -1000.f;
                walk->flags &= static_cast<std::uint16_t>(~anim_flag::Playing);
                run->flags &= static_cast<std::uint16_t>(~anim_flag::Playing);
                walk->blendAmount = 0.f;
                run->blendAmount = 0.f;
                walk->blendDelta = 0.f;
                run->blendDelta = 0.f;
            } else if (sprint->blendDelta >= 0.f) { // 0x60B1A3
                sprint->flags |= anim_flag::BlendAutoRemove;
                sprint->blendDelta = -1.f;
                run->blendDelta = 1.f;
            }
            s.moveState = s.moveBlendRatio > 1.f ? PedMoveState::Run : PedMoveState::Walk; // 0x60B1C5
        } else if (walkStart) { // 0x60B1EE
            walk->flags &= static_cast<std::uint16_t>(~anim_flag::Playing);
            run->flags &= static_cast<std::uint16_t>(~anim_flag::Playing);
            walk->blendAmount = 0.f;
            run->blendAmount = 0.f;
        } else if (s.moveState == PedMoveState::Sprint) { // 0x60B210
            if (!sprint) {
                if (run->blendAmount < 1.f) {
                    if (walk->blendAmount == 0.f && run->blendAmount == 0.f) {
                        walk->blendAmount = 1.f;
                    }
                    if (run->blendDelta <= 0.f) {
                        run = anims.BlendAnimation(in.animGroup, Run, 4.f);
                    }
                    s.moveBlendRatio = run->blendDelta + 1.f;
                } else {
                    sprint = anims.BlendAnimation(in.animGroup, Sprint, 2.f); // 0x60B2A6
                }
            } else if (sprint->blendDelta < 0.f) { // 0x60B2CA
                sprint->blendDelta = 2.f;
                run->blendDelta = -2.f;
            }
            if (sprint) { // 0x60B2E8
                out.statsSprinting = true;
            }
        } else if (s.moveBlendRatio < 1.f) { // 0x60B2FA
            walk->blendAmount = 1.f;
            run->blendAmount = 0.f;
            walk->blendDelta = 0.f;
            run->blendDelta = 0.f;
            s.moveState = PedMoveState::Walk;
        } else if (s.moveBlendRatio < 2.f) {
            walk->blendAmount = 2.f - s.moveBlendRatio;
            run->blendAmount = s.moveBlendRatio - 1.f;
            walk->blendDelta = 0.f;
            run->blendDelta = 0.f;
            s.moveState = PedMoveState::Run;
        } else {
            walk->blendAmount = 0.f;
            run->blendAmount = 1.f;
            walk->blendDelta = 0.f;
            run->blendDelta = 0.f;
            s.moveState = PedMoveState::Run;
            out.statsRunning = true;
        }
    }

    if (s.adrenaline) { // 0x60B39F
        float speed;
        if (in.timeInMilliseconds > s.adrenalineEndTime && !in.adrenalineCheat) {
            s.adrenaline = false;
            out.timeScale = 1.f;
            speed = 1.f;
        } else {
            out.timeScale = 1.f / 3.f; // 0x3EAAAAAB
            speed = 2.f;
        }
        out.timeScaleSet = true;
        if (walkStart) {
            walkStart->speed = speed;
        }
        if (walk) {
            walk->speed = speed;
        }
        if (run) {
            run->speed = speed;
        }
        if (sprint) {
            sprint->speed = speed;
        }
    }
    if (sprint) { // 0x60B402
        if (in.cameraMode == 15) {
            sprint->speed = 0.7f; // 0x3F333333
        } else {
            const float result = GetButtonSprintResults(SprintType::Ground);
            sprint->speed = 1.f > result ? 1.f : result;
        }
    }
}

}
