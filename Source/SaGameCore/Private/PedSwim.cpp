// CTaskComplexInWater and CTaskSimpleSwim of a player in water, from gta-reversed afbc26d7
// (TaskSimpleSwim.cpp, TaskComplexInWater.cpp) checked against the gta_sa.exe 1.0 US disassembly
// where noted. docs/notes/ped-water.ru.md lists what is left out.
#include "PedClimbInternal.h"
#include "PedJumpInternal.h"
#include "PedPhysicsInternal.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace sa::jumptask {
namespace {

constexpr float kSwimStopTime = 15.0f;                          // 0x8D2FC0
constexpr float kDiveUnderAngle = -35.0f * std::numbers::pi_v<float> / 180.0f; // 0x8D2FC4 in degrees
constexpr float kPi = 3.1415927f;
constexpr std::uint16_t kFinishAutoRemove = 0x8;                // ANIMATION_IS_FINISH_AUTO_REMOVE
constexpr std::uint16_t kPartial = 0x10;

AnimBlendAssociation* Get(Context& c, std::int32_t animId) {
    return RpAnimBlendClumpGetAssociation(c.clump, animId);
}

float LimitAngle(float a) {
    if (a > kPi) {
        a -= 2.0f * kPi;
    } else if (a < -kPi) {
        a += 2.0f * kPi;
    }
    return a;
}

PlayerControlInputs ControlInputs(const Context& c) {
    PlayerControlInputs in;
    in.timeStep = c.in.timeStep;
    in.timeInMilliseconds = c.in.timeInMilliseconds;
    in.timeCanRunMax = c.in.timeCanRunMax;
    return in;
}

}

SimpleSwim::~SimpleSwim() = default;

// 0x68B100
bool SimpleSwim::MakeAbortable(Context& c, int priority, const Event* event) {
    if (priority == kAbortImmediate) {
        c.anims.BlendAnimation(c.clump, c.in.climb.animGroup, swim_anim::Idle, 1000.0f);
        c.ped.moveState = 1;
        c.player.moveState = PedMoveState::Still;
        if (animId != jump_anim::NoAnimationSet) {
            if (AnimBlendAssociation* a = Get(c, animId)) {
                a->blendDelta = -1000.0f;
            }
        }
        return true; // RestoreHeadingRate and the ripples are the host's
    }
    if (!event) {
        return false;
    }
    return event->priority >= 71 ||
        (event->type == kEventDamage && event->damage && event->damage->response.healthZero);
}

// 0x68B1C0
bool SimpleSwim::ProcessPed(Context& c) {
    PedPhysicsState& ped = c.ped;
    if (climbEntity >= 0) {
        c.anims.BlendAnimation(c.clump, c.in.climb.animGroup, swim_anim::Idle, 8.0f);
        ped.moveState = 1;
        c.player.moveState = PedMoveState::Still;
        return true;
    }
    if (ped.swimStopTime > kSwimStopTime || (ped.pedFlags[0] & PedFlag::kInVehicle) != 0) {
        AnimBlendAssociation* a = animId != jump_anim::NoAnimationSet ? Get(c, animId) : nullptr;
        std::int32_t next = swim_anim::Idle;
        ped.moveState = 1;
        c.player.moveState = PedMoveState::Still;
        if (a) {
            if (a->animId == climb_anim::ClimbJump) {
                a->flags = static_cast<std::uint16_t>(a->flags | kFinishAutoRemove);
            } else {
                a->blendDelta = -4.0f;
            }
            if (animId == swim_anim::Breast) {
                next = swim_anim::Walk;
                ped.moveState = 4;
                c.player.moveState = PedMoveState::Walk;
            } else if (animId == swim_anim::Crawl) {
                next = swim_anim::Run;
                ped.moveState = 6;
                c.player.moveState = PedMoveState::Run;
            }
        }
        c.anims.BlendAnimation(c.clump, c.in.climb.animGroup, next, 4.0f);
        return true;
    }
    ped.pedFlags[0] &= ~PedFlag::kIsInTheAir;
    if (IsPlayer(ped) && c.pad && c.control) {
        ProcessControlInput(c);
        // CPlayerPed::HandlePlayerBreath: underwater sprinting uses air, the more the faster.
        float rate = 1.0f;
        const bool under = state == swim_state::UnderwaterSprinting;
        if (under) {
            if (const AnimBlendAssociation* a = Get(c, swim_anim::Under)) {
                rate = a->speed * a->blendAmount + 1.0f;
            }
        }
        HandlePlayerBreath(c, under, rate);
        // CPed::Say(CTX_GLOBAL_PAIN_CJ_SWIM_GASP) below half the lungs, except underwater sprinting.
        if (!under && c.in.airInLung * 0.5f > ped.breath) {
            c.said = 0x164;
        }
        ped.moveState = 0; // SetMoveState(PEDMOVE_NONE)
        c.player.moveState = PedMoveState::None;
    }
    // Other peds (ProcessControlAI, their drowning while underwater) are not ported.
    ProcessSwimAnims(c);
    ProcessSwimmingResistance(c);
    return false;
}

// 0x688A90
void SimpleSwim::ProcessControlInput(Context& c) {
    PlayerPedState& data = c.player;
    if (!finishedBlending || !animBlockRef) {
        data.moveBlendRatio = 0.0f;
        return;
    }
    const PadInput& pad = *c.pad;
    float walkX = static_cast<float>(pad.GetPedWalkLeftRight()) / 128.0f;
    float walkY = static_cast<float>(pad.GetPedWalkUpDown()) / 128.0f;
    float magnitude = std::sqrt(walkX * walkX + walkY * walkY);
    if (state < swim_state::Sprinting) {
        if (pad.JumpJustDown()) {
            state = swim_state::BackToSurface;
        } else if (pad.WeaponJustDown()) {
            state = swim_state::DiveUnderwater;
            data.moveBlendRatio = 0.0f;
        }
    }
    const float ts = c.in.timeStep;
    PlayerControlInputs in = ControlInputs(c);
    switch (state) {
    case swim_state::Tread:
    case swim_state::Sprint:
    case swim_state::Sprinting: {
        // The PC's mouse-steered third person (CCamera::m_bUseMouse3rdPerson, 0x689131): the
        // camera's heading, FPATAN stored as a float (looking behind, which adds pi, is not ported).
        const Vector3& front = c.in.cameraFront;
        data.aimingRotation = static_cast<float>(std::atan2(-static_cast<double>(front.x), static_cast<double>(front.y)));
        const float target = -walkY;
        const float step = ts * 0.07f;
        if (target - data.moveBlendRatio > step) {
            data.moveBlendRatio += step;
        } else {
            data.moveBlendRatio = target;
        }
        // 0x6891CC: the heading error from the stored headings, brought into [-pi, pi] by one
        // turn, times 10, limited to [-1, 1].
        float rotation = -(data.aimingRotation - c.ped.currentRotation);
        if (rotation > kPi) {
            rotation -= 2.0f * kPi;
        } else if (rotation < -kPi) {
            rotation += 2.0f * kPi;
        }
        rotation = std::clamp(rotation * 10.0f, -1.0f, 1.0f);
        // 0x689350..0x689474: the turn feeds the aim (+0x30), the sprinting body's yaw (+0x28) and,
        // for a breast stroke, the torso with the size of the turn (FABS of the same value).
        aimingRotation = ts * 0.08f * rotation + aimingRotation;
        if (state == swim_state::Sprinting) {
            turningRotationY = ts * 0.04f * rotation + turningRotationY;
        } else if (state == swim_state::Sprint) {
            upperTorsoRotationX = std::fabs(rotation) * ts * 0.04f + upperTorsoRotationX;
        }
        if (state == swim_state::Sprinting && c.in.water) {
            const Vector3& p = c.ped.matrix.position;
            const Vector3& f = c.ped.matrix.forward;
            float ahead = 0.0f, behind = 0.0f;
            if (c.in.water->GetWaterLevel({p.x + f.x, p.y + f.y, p.z + f.z}, ahead, true, c.in.waterWaves) &&
                c.in.water->GetWaterLevel({p.x - f.x, p.y - f.y, p.z - f.z}, behind, true, c.in.waterWaves)) {
                rotationX = std::atan2(ahead - behind, 2.0f);
            }
        }
        if (c.control->ControlButtonSprint(pad, in, SprintType::Water) < 1.0f) {
            state = data.moveBlendRatio > 0.5f ? swim_state::Sprint : swim_state::Tread;
        } else {
            state = swim_state::Sprinting;
        }
        break;
    }
    case swim_state::DiveUnderwater:
        if (stateChanger > 0.0f) {
            stateChanger = 0.0f;
        }
        break;
    case swim_state::UnderwaterSprinting: {
        // The mouse-steered branch (CCamera::m_bUseMouse3rdPerson), 0x688B90..0x688F60. The
        // camera's front sets the ped's aim heading; the heading error, scaled by 10 (0x85862C) and
        // limited to [-1, 1], turns the swimmer, and the front's pitch against m_fRotationX
        // (+0x24) tilts it. Not ported: GetLookDirection() != 3 (looking behind or aside) flips the
        // front's x and y and zeroes its z first; the pad-steered branch (0x688D64..).
        constexpr float kTurnYaw = 0.04f;        // 0x870888 -> m_fTurningRotationY (+0x28)
        constexpr float kTurnAim = 0.08f;        // 0x87088C -> m_fAimingRotation (+0x30)
        constexpr float kPitchRate = 0.02f;      // 0x870884
        constexpr float kRollPerYaw = -0.08f;    // 0x870890, also the rate of +0x2C
        constexpr float kYawForFullRoll = 0.5f;  // 0x8708A4
        constexpr float kSink = 0.001f;          // 0x8708B4: multiplied, not a division by 1000
        constexpr float kPitchLimit = std::bit_cast<float>(0x3FB2B8C3u); // 0x870948, 80 degrees; 0x870944 = -it
        const Vector3 front = c.in.cameraFront;
        // FPATAN is stored to the ped's aim as a float, but the heading error is taken from the
        // unrounded value still on the stack (FSUB rounds the difference once).
        const double heading = std::atan2(-static_cast<double>(front.x), static_cast<double>(front.y));
        data.aimingRotation = static_cast<float>(heading);
        const float headingError = -static_cast<float>(heading - static_cast<double>(c.ped.currentRotation));
        const float yawError = std::clamp(LimitAngle(headingError) * 10.0f, -1.0f, 1.0f);
        turningRotationY = ts * kTurnYaw * yawError + turningRotationY;
        aimingRotation = ts * kTurnAim * yawError + aimingRotation;
        // The CRT asin (0x821E70, _CIasin) takes FPATAN(x, FSQRT((1 + x) * (1 - x))) at the
        // game's precision control (24 bits): the sum, difference, product and root round to
        // float, FPATAN does not; FSUB then subtracts the tilt and rounds once.
        const double z = static_cast<double>(front.z);
        const float onePlus = static_cast<float>(1.0 + z), oneMinus = static_cast<float>(1.0 - z);
        const double asinZ = std::atan2(z, static_cast<double>(std::sqrt(onePlus * oneMinus)));
        const float pitchGap = static_cast<float>(asinZ - static_cast<double>(rotationX));
        const float pitchError = std::clamp(pitchGap * 10.0f, -1.0f, 1.0f);
        if (stateChanger == 0.0f || pitchError > 0.0f) {
            rotationX = ts * kPitchRate * pitchError + rotationX;
        }
        const float yawShare = std::clamp(turningRotationY / kYawForFullRoll, -1.0f, 1.0f);
        const float roll = std::clamp(yawShare * kRollPerYaw * yawError + pitchError, -1.0f, 1.0f);
        upperTorsoRotationX = ts * kRollPerYaw * roll + upperTorsoRotationX;
        rotationX = std::clamp(ts * kSink + rotationX, -kPitchLimit, kPitchLimit);
        if (data.timeCanRun <= 0.0f) {
            data.timeCanRun = 0.1f; // 0x3DCCCCCD into CPlayerPedData +0x18
        }
        c.control->ControlButtonSprint(pad, in, SprintType::Underwater);
        break;
    }
    default:
        break;
    }
    (void)magnitude;
    // 0x6894A0..: the angles relax by pow(rate, ts) each step (0.95 at 0x8708A8/0x8708B0, 0.92 at
    // 0x8708AC); the CRT pow leaves a binary64 on the stack that multiplies each angle before the
    // store rounds it (MulPow). An angle within 0.01 of zero is set to zero.
    const auto relax = [ts](float& angle, float rate) {
        if (angle > 0.01f || angle < -0.01f) {
            angle = pedphys::MulPow(pedphys::PowDouble(rate, ts), angle);
        } else {
            angle = 0.0f;
        }
    };
    relax(turningRotationY, 0.95f);
    if (state != swim_state::UnderwaterSprinting && state != swim_state::Sprinting) {
        relax(rotationX, 0.95f);
    }
    const float decay = state == swim_state::DiveUnderwater || state == swim_state::BackToSurface ? 0.95f : 0.92f;
    if (aimingRotation > 0.01f || aimingRotation < -0.01f || upperTorsoRotationX > 0.01f ||
        upperTorsoRotationX < -0.01f) {
        const double f = pedphys::PowDouble(decay, ts);
        aimingRotation = pedphys::MulPow(f, aimingRotation);
        upperTorsoRotationX = pedphys::MulPow(f, upperTorsoRotationX);
    } else {
        aimingRotation = 0.0f;
        upperTorsoRotationX = 0.0f;
    }
    if (state == swim_state::Sprint) {
        c.control->HandleSprintEnergy(false, 0.5f, in);
    } else if (state != swim_state::Sprinting) {
        c.control->HandleSprintEnergy(false, 1.0f, in);
    }
}

// 0x6899F0
void SimpleSwim::ProcessSwimAnims(Context& c) {
    PedPhysicsState& ped = c.ped;
    const Vector3& p = ped.matrix.position;
    AnimBlendAssociation* tread = Get(c, swim_anim::Tread);
    if (finishedBlending) {
        if (tread && tread->blendAmount < 1.0f && tread->blendDelta <= 0.0f) {
            c.anims.BlendAnimation(c.clump, 0, swim_anim::Tread, 8.0f);
        }
    } else {
        if (tread || (tread = c.anims.BlendAnimation(c.clump, 0, swim_anim::Tread, 8.0f)) != nullptr) {
            if (tread->blendAmount >= 1.0f) {
                finishedBlending = true;
            }
        }
        for (AnimBlendAssociation& a : c.clump.associations) { // RpAnimBlendClumpSetBlendDeltas(0x10, -8)
            if ((a.flags & kPartial) != 0) {
                a.blendDelta = -8.0f;
            }
        }
        float level = 0.0f;
        if (IsPlayer(ped) && state == swim_state::Tread && c.in.water &&
            c.in.water->GetWaterLevel(p, level, true, c.in.waterWaves) && level - 2.0f > p.z) {
            state = swim_state::UnderwaterSprinting;
        }
    }
    // The swim block is resident in the port: its reference is taken at once.
    animBlockRef = c.anims.GetAnimationBlock("swim") != nullptr;
    if (!finishedBlending || !animBlockRef) {
        return;
    }
    switch (state) {
    case swim_state::Tread: {
        if (animId == swim_anim::Tread) {
            break;
        }
        constexpr struct {
            std::int32_t anim;
            float delta;
        } kOut[] = {{swim_anim::Breast, -1.0f}, {swim_anim::Crawl, -1.0f}, {swim_anim::DiveUnder, -4.0f},
                    {swim_anim::Under, -2.0f}, {swim_anim::Glide, -2.0f}, {swim_anim::JumpOut, -4.0f},
                    {climb_anim::ClimbJump, -4.0f}};
        for (const auto& [anim, delta] : kOut) {
            if (AnimBlendAssociation* a = Get(c, anim)) {
                a->blendDelta = delta;
            }
        }
        animId = swim_anim::Tread;
        break;
    }
    case swim_state::Sprint:
        if (animId == swim_anim::Breast) {
            AnimBlendAssociation* a = Get(c, swim_anim::Breast);
            if (!a) {
                state = swim_state::Tread;
                break;
            }
            a->speed = c.player.moveBlendRatio;
        } else {
            c.anims.BlendAnimation(c.clump, swim_anim::Group, swim_anim::Breast, 2.0f);
            animId = swim_anim::Breast;
        }
        break;
    case swim_state::Sprinting:
        if (animId == swim_anim::Crawl) {
            AnimBlendAssociation* a = Get(c, swim_anim::Crawl);
            if (!a) {
                state = swim_state::Tread;
                break;
            }
            const float sprint = c.control ? c.control->GetButtonSprintResults(SprintType::Water) : 1.0f;
            a->speed = std::max(1.0f, sprint);
        } else {
            c.anims.BlendAnimation(c.clump, swim_anim::Group, swim_anim::Crawl, 2.0f);
            animId = swim_anim::Crawl;
        }
        break;
    case swim_state::DiveUnderwater:
        if (animId == swim_anim::DiveUnder) {
            AnimBlendAssociation* a = Get(c, swim_anim::DiveUnder);
            if (!a) {
                state = swim_state::Tread;
                break;
            }
            if (a->hierarchy->totalTime == a->currentTime) {
                state = swim_state::UnderwaterSprinting;
            }
        } else {
            c.anims.BlendAnimation(c.clump, swim_anim::Group, swim_anim::DiveUnder, 8.0f);
            animId = swim_anim::DiveUnder;
        }
        break;
    case swim_state::UnderwaterSprinting:
        if ((animId == swim_anim::Under || animId == swim_anim::Glide) && stateChanger >= 0.0f) {
            const float sprint = c.control ? c.control->GetButtonSprintResults(SprintType::Underwater) : 0.0f;
            if (sprint >= 1.0f) {
                AnimBlendAssociation* a = Get(c, swim_anim::Under);
                if (!a || a->blendDelta < 0.0f || a->blendAmount == 0.0f) {
                    a = c.anims.BlendAnimation(c.clump, swim_anim::Group, swim_anim::Under, 4.0f);
                }
                if (a && a->hierarchy->totalTime == a->currentTime) {
                    a->Start(0.0f);
                    a->speed = std::max(0.7f, sprint);
                }
                animId = swim_anim::Under;
            } else {
                AnimBlendAssociation* a = Get(c, swim_anim::Glide);
                if (!a || a->blendDelta < 0.0f || a->blendAmount == 0.0f) {
                    c.anims.BlendAnimation(c.clump, swim_anim::Group, swim_anim::Glide, 4.0f);
                }
                animId = swim_anim::Glide;
            }
        } else if (AnimBlendAssociation* a = Get(c, swim_anim::Under)) {
            if (stateChanger < 0.0f && a->blendAmount >= 0.99f) {
                rotationX = stateChanger > -2.0f ? kDiveUnderAngle : 80.0f * kPi / 180.0f;
                stateChanger = 0.0f;
            }
        } else {
            c.anims.BlendAnimation(c.clump, swim_anim::Group, swim_anim::Under, 1000.0f);
            stateChanger = animId == swim_anim::Tread || animId == jump_anim::NoAnimationSet ? -2.0f : -1.0f;
            animId = swim_anim::Under;
        }
        break;
    case swim_state::BackToSurface:
        if (animId == swim_anim::JumpOut) {
            if (AnimBlendAssociation* a = Get(c, swim_anim::JumpOut)) {
                if (a->hierarchy->totalTime / 4.0f <= a->timeStep + a->currentTime) {
                    if (AnimBlendAssociation* jump = c.anims.BlendAnimation(c.clump, 0, climb_anim::ClimbJump, 8.0f)) {
                        jump->flags = static_cast<std::uint16_t>(jump->flags | kFinishAutoRemove);
                    }
                    animId = climb_anim::ClimbJump;
                }
                break;
            }
        } else if (animId != climb_anim::ClimbJump) {
            c.anims.BlendAnimation(c.clump, swim_anim::Group, swim_anim::JumpOut, 8.0f);
            animId = swim_anim::JumpOut;
            ped.moveSpeed.z = 8.0f / ped.mass;
            climbEntity = TestForClimb(c, *this, climbPos, climbAngle, climbSurface, true);
            if (climbEntity < 0) {
                climbEntity = -1;
            }
            break;
        } else if (Get(c, climb_anim::ClimbJump)) {
            float level = 0.0f;
            if (c.in.water && c.in.water->GetWaterLevel(p, level, true, c.in.waterWaves)) {
                if (p.z + 0.5f < level) {
                    return;
                }
                break;
            }
        }
        state = swim_state::Tread;
        break;
    default:
        break;
    }
    // 0x68A178: only a moving player or underwater sprinting accumulates swim stats.
    if (IsPlayer(ped) && (c.player.moveBlendRatio>.5f || state==swim_state::UnderwaterSprinting)
        && c.in.updateSwimmingStats)
        c.in.updateSwimmingStats(state==swim_state::UnderwaterSprinting,state==swim_state::Sprinting);
}

// 0x68A1D0: the clump's associations and the water level for sa::ProcessSwimmingResistance.
void SimpleSwim::ProcessSwimmingResistance(Context& c) {
    PedPhysicsState& ped = c.ped;
    const auto sample = [&](std::int32_t id) {
        SwimAnimSample out;
        if (const AnimBlendAssociation* a = Get(c, id)) {
            out = {true, a->blendAmount, a->blendDelta, a->currentTime, a->hierarchy->totalTime};
        }
        return out;
    };
    SwimResistanceInputs in;
    in.timeStep = c.in.timeStep;
    in.rate = c.in.rate;
    in.right = ped.matrix.right;
    in.forward = ped.matrix.forward;
    in.mass = ped.mass;
    in.physicalFlags = ped.physicalFlags;
    in.animShiftX = ped.animMovingShiftLocalX;
    in.animShiftY = ped.animMovingShiftLocalY;
    in.breast = sample(swim_anim::Breast);
    in.crawl = sample(swim_anim::Crawl);
    in.diveUnder = sample(swim_anim::DiveUnder);
    in.jumpOut = sample(swim_anim::JumpOut);
    in.climbJump = sample(climb_anim::ClimbJump);
    if (c.in.water) {
        in.waterLevel = [&c](const Vector3& p, float& level) {
            return c.in.water->GetWaterLevel(p, level, true, c.in.waterWaves);
        };
    }
    SwimResistanceState s{state, rotationX, stateChanger, ped.matrix.position, ped.moveSpeed};
    sa::ProcessSwimmingResistance(s, in);
    state = s.state;
    rotationX = s.rotationX;
    stateChanger = s.stateChanger;
    ped.matrix.position = s.position;
    ped.moveSpeed = s.moveSpeed;
}

// CTaskComplexInWater (0x635110 / 0x635200) for the player.
std::unique_ptr<Task> ComplexInWater::CreateFirstSubTask(Context& c) {
    c.ped.swimStopTime = 0.0f;
    if (IsPlayer(c.ped)) {
        return std::make_unique<SimpleSwim>();
    }
    if ((c.ped.pedFlags[1] & 0x100000) == 0) { // !bDrownsInWater
        return std::make_unique<ComplexDie>(weapon_type::Drowning, 0, jump_anim::Drown, 4.0f, 0.0f);
    }
    return std::make_unique<SimpleSwim>(); // group members and mission peds swim (not ported apart)
}

std::unique_ptr<Task> ComplexInWater::CreateNextSubTask(Context& c) {
    if (sub && sub->Type() == task_type::SimpleSwim) {
        const auto& swim = static_cast<const SimpleSwim&>(*sub);
        if (swim.climbEntity >= 0) {
            c.ped.pedFlags[0] |= PedFlag::kIsInTheAir;
            // ms_fMinForStretchGrab (1.4): a near handhold is pulled up to, a far one grabbed.
            const std::int8_t height = swim.climbPos.z - c.ped.matrix.position.z < 1.4f ? climb_height::PullUp
                                                                                      : climb_height::Grab;
            c.ped.climbTaskHeight = 0;
            return std::make_unique<Climb>(swim.climbEntity, swim.climbPos, swim.climbAngle, swim.climbSurface, height,
                                           false);
        }
    }
    return nullptr;
}

void HandlePlayerBreath(Context& c, bool decrease, float multiplier) {
    sa::HandlePlayerBreath(c.ped, c.physics, c.in.timeStep, decrease, multiplier, c.in.airInLung,
                           c.in.infiniteOxygenCheat);
}

}

namespace sa {

PedJumpTask::PedJumpTask(PedJumpContext& context, PedInWaterResponse)
    : root_(std::make_unique<jumptask::ComplexInWater>()) {
    jumptask::AddSubTasks(root_.get(), context);
    if (!jumptask::LastOf(root_.get())->IsSimple()) {
        root_.reset();
        status_ = PedJumpStatus::Finished;
    }
}

bool PedJumpTask::Swim(SwimState& out) const {
    if (!root_) {
        return false;
    }
    const jumptask::Task* leaf = jumptask::LastOf(root_.get());
    if (leaf->Type() != task_type::SimpleSwim) {
        return false;
    }
    const auto& swim = static_cast<const jumptask::SimpleSwim&>(*leaf);
    out = {swim.state, swim.rotationX, swim.turningRotationY, swim.upperTorsoRotationX, swim.aimingRotation};
    return true;
}

}

namespace sa {
namespace {

using pedphys::MulPow;
using pedphys::PowDouble;
using pedphys::Round24;

// fsub of a binary64 x87 value from a float at precision control 24: the exact difference
// rounded once to a 24-bit mantissa (round-to-odd in binary64 keeps that rounding exact).
float SubRound24(float a, double b) {
    const double da = a;
    double s = da - b;
    const double bb = s - da;
    const double error = (da - (s - bb)) + (-b - bb);
    if (error != 0.0) {
        const auto bits = std::bit_cast<std::uint64_t>(s);
        if ((bits & 1u) == 0) {
            s = std::nextafter(s, error > 0.0 ? HUGE_VAL : -HUGE_VAL);
        }
    }
    return static_cast<float>(Round24(s));
}

}

// 0x68A1D0 CTaskSimpleSwim::ProcessSwimmingResistance. The x87 runs at precision control 24, so
// float arithmetic follows it; fcos, fsin and the CRT pow leave full-width results that the next
// operation rounds once (MulPow, SubRound24).
void ProcessSwimmingResistance(SwimResistanceState& s, const SwimResistanceInputs& in) {
    constexpr float kFourOverPi = std::bit_cast<float>(0x3FA2F983u); // 0x870950
    constexpr float kQuarterPi = std::bit_cast<float>(0x3F490FDBu);  // 0x859AB0
    float submerge = -1.0f;
    Vector3 shift{};
    const Vector3& right = in.right;
    const Vector3& forward = in.forward;
    // m_vecAnimMovingShiftLocal is this frame's displacement of the animation: with sim-rate the
    // 30 FPS frame's, so that the speed it sets is the same (HighFpsFixes swimmingMovement).
    const float shiftScale = in.rate.scaled ? 1.0f / in.rate.frames : 1.0f;
    const float lx = in.animShiftX * shiftScale, ly = in.animShiftY * shiftScale;
    const float ts = in.timeStep;
    switch (s.state) {
    case swim_state::Tread:
    case swim_state::Sprint:
    case swim_state::Sprinting: {
        float sum = 0.0f, rest = 1.0f;
        if (in.breast.present) {
            sum = 0.4f * in.breast.blendAmount;
            rest = 1.0f - in.breast.blendAmount;
        }
        if (in.crawl.present) {
            sum = 0.2f * in.crawl.blendAmount + sum;
            rest -= in.crawl.blendAmount;
        }
        if (rest < 0.0f) { // fcomp 0 with rest: a NaN is kept
            rest = 0.0f;
        }
        submerge = rest * 0.55f + sum;
        shift = {ly * forward.x + lx * right.x, ly * forward.y + lx * right.y, ly * forward.z + lx * right.z};
        break;
    }
    case swim_state::DiveUnderwater:
        shift = {ly * forward.x + lx * right.x, ly * forward.y + lx * right.y, ly * forward.z + lx * right.z};
        if (in.diveUnder.present) {
            shift.z = in.diveUnder.currentTime / in.diveUnder.totalTime * -0.1f;
        }
        break;
    case swim_state::UnderwaterSprinting: {
        // fcos stays on the stack for the three products with the forward axis.
        const double cosine = std::cos(static_cast<double>(s.rotationX));
        const double sine = std::sin(static_cast<double>(s.rotationX));
        shift.x = MulPow(cosine, forward.x) * ly + lx * right.x;
        shift.y = MulPow(cosine, forward.y) * ly + lx * right.y;
        shift.z = MulPow(sine, ly) + (MulPow(cosine, forward.z) * ly + lx * right.z) + 0.01f;
        break;
    }
    case swim_state::BackToSurface: {
        const SwimAnimSample& a = in.climbJump.present ? in.climbJump : in.jumpOut;
        if (!a.present || !(a.totalTime > a.currentTime)) {
            return;
        }
        if (!(a.blendAmount >= 1.0f) && !(a.blendDelta > 0.0f)) {
            return;
        }
        // CPhysical::ApplyMoveForce(0, 0, ts * m * 0.3 * 0.008) (0x4ABBA0, 0x5429F0).
        if ((in.physicalFlags & (PedPhysicalFlag::kDisableMoveForce | PedPhysicalFlag::kInfiniteMass)) == 0) {
            float z = ts * in.mass * 0.3f * 0.008f;
            if ((in.physicalFlags & PedPhysicalFlag::kDisableZ) != 0) {
                z = 0.0f;
            }
            const float inverse = 1.0f / in.mass;
            s.moveSpeed.z = z * inverse + s.moveSpeed.z;
        }
        return;
    }
    default:
        break; // the switch's default: no shift, the speed still decays
    }
    // pow(0.9, ts) stays on the stack; 1 - pow rounds once.
    const double keep = PowDouble(0.9f, ts);
    const float gain = SubRound24(1.0f, keep);
    const float gx = shift.x * gain, gy = shift.y * gain, gz = gain * shift.z;
    s.moveSpeed = {MulPow(keep, s.moveSpeed.x) + gx, MulPow(keep, s.moveSpeed.y) + gy,
                   MulPow(keep, s.moveSpeed.z) + gz};
    Vector3& p = s.position;
    float level = 0.0f;
    // The query is ahead of the ped in x and y, at its own height.
    const Vector3 ahead{ts * s.moveSpeed.x + p.x, ts * s.moveSpeed.y + p.y, p.z};
    if (in.waterLevel && in.waterLevel(ahead, level)) {
        if (s.state == swim_state::UnderwaterSprinting && !(s.stateChanger < 0.0f)) {
            if (0.65f + p.z > level && s.rotationX > kQuarterPi) {
                s.state = swim_state::Tread;
                s.stateChanger = 0.0f;
            } else if (!(s.rotationX < 0.0f)) {
                // The 0.95 decays are once a frame (sim-rate: their shares; HighFpsFixes swimPitchRate).
                if (!(0.65f + p.z > level)) {
                    s.stateChanger = !(s.stateChanger > 0.001f) ? 0.0f : s.stateChanger * in.rate.Decay(0.95f);
                } else {
                    const float minimum = 0.05f * 0.5f;
                    if (s.stateChanger > minimum) {
                        s.stateChanger *= in.rate.Decay(0.95f);
                    }
                    if (s.stateChanger < minimum) {
                        s.stateChanger = std::min(minimum, ts * 0.002f + s.stateChanger); // FUN_00404330
                    }
                    s.rotationX = ts * s.stateChanger + s.rotationX;
                    submerge = s.rotationX * kFourOverPi * (0.55f - 0.2f) * 0.75f + 0.2f;
                }
            } else {
                const double sine = std::sin(static_cast<double>(s.rotationX));
                if (!(SubRound24(p.z, sine) + 0.65f > level)) {
                    s.stateChanger = !(s.stateChanger > 0.001f) ? 0.0f : s.stateChanger * in.rate.Decay(0.95f);
                } else {
                    s.stateChanger = ts * 0.002f + s.stateChanger;
                    if (s.stateChanger > 0.05f) {
                        s.stateChanger = 0.05f;
                    }
                }
                s.rotationX = ts * s.stateChanger + s.rotationX;
            }
        }
        if (submerge > 0.0f) {
            const float depth = level - (submerge + p.z);
            // The lift to the water line is limited by the frame's time step (sim-rate: the 30 FPS
            // frame's; HighFpsFixes swimmingMovement).
            const float liftStep = in.rate.scaled ? ts / in.rate.frames : ts;
            float dz = depth / ts;
            const float lift = liftStep * 0.1f;
            if (dz > lift) {
                dz = lift;
            }
            if (dz < -lift) {
                dz = -lift;
            }
            dz -= s.moveSpeed.z;
            const float limit = ts * 0.02f;
            if (dz > limit) {
                dz = limit;
            }
            if (dz < -limit) {
                dz = -limit;
            }
            s.moveSpeed.z = dz + s.moveSpeed.z;
        }
    }
    if (p.z < -69.0f) {
        p.z = -69.0f;
        if (s.moveSpeed.z < 0.0f) {
            s.moveSpeed.z = 0.0f;
        }
    }
}

void SwimControlInput(SwimControlTask& task, PedJumpContext& context) {
    jumptask::SimpleSwim swim;
    swim.finishedBlending = task.finishedBlending;
    swim.animBlockRef = task.animBlockRef;
    swim.state = task.state;
    swim.rotationX = task.rotationX;
    swim.turningRotationY = task.turningRotationY;
    swim.upperTorsoRotationX = task.upperTorsoRotationX;
    swim.aimingRotation = task.aimingRotation;
    swim.stateChanger = task.stateChanger;
    swim.ProcessControlInput(context);
    task.state = swim.state;
    task.rotationX = swim.rotationX;
    task.turningRotationY = swim.turningRotationY;
    task.upperTorsoRotationX = swim.upperTorsoRotationX;
    task.aimingRotation = swim.aimingRotation;
    task.stateChanger = swim.stateChanger;
}

}
