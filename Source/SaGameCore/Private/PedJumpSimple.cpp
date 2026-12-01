// The jump's simple tasks from the gta_sa.exe 1.0 US disassembly. The game thread runs the x87
// unit at single precision, so every operation rounds to float in the order written here.
#include "PedClimbInternal.h"

#include "PedPhysicsInternal.h"

#include <bit>
#include <cmath>

namespace sa::jumptask {
namespace {

constexpr std::uint32_t kStanding = PedFlag::kIsStanding;
constexpr std::uint32_t kInTheAir = PedFlag::kIsInTheAir;
constexpr std::int32_t kEventStuckInAir = 0x5D;
constexpr std::int32_t kPedStateAbseil = 0x27, kPedStateDie = 0x36, kPedStateDead = 0x37;
constexpr std::int32_t kMoveSprint = 7;
constexpr std::int32_t kMaxSlowFallFrames = 10; // CTaskSimpleInAir::ms_nMaxSlowFallFrames (0x8D2EF8)

AnimBlendAssociation* Get(Context& c, std::int32_t animId) {
    return RpAnimBlendClumpGetAssociation(c.clump, animId);
}

AnimBlendAssociation* Blend(Context& c, std::int32_t animId, float delta) {
    return c.anims.BlendAnimation(c.clump, 0, animId, delta); // ANIM_GROUP_DEFAULT
}

bool TestCollision(Context& c, bool applySpeed) {
    return TestPedCollision(c.physics, c.ped, applySpeed);
}

// fsin/fcos of the rotation (Unicorn and the C runtime: binary64) times a float, rounded once.
float SinTimes(float angle, float value) {
    return pedphys::MulPow(std::sin(static_cast<double>(angle)), value);
}
float CosTimes(float angle, float value) {
    return pedphys::MulPow(std::cos(static_cast<double>(angle)), value);
}

}

void ApplyMoveForce(PedPhysicsState& ped, float x, float y, float z) {
    if ((ped.physicalFlags & (PedPhysicalFlag::kDisableMoveForce | PedPhysicalFlag::kInfiniteMass)) != 0) {
        return;
    }
    if ((ped.physicalFlags & PedPhysicalFlag::kDisableZ) != 0) {
        z = 0.0f;
    }
    const float inverse = 1.0f / ped.mass;
    const float dx = x * inverse, dy = y * inverse, dz = z * inverse;
    ped.moveSpeed.x = dx + ped.moveSpeed.x;
    ped.moveSpeed.y = dy + ped.moveSpeed.y;
    ped.moveSpeed.z = dz + ped.moveSpeed.z;
}

// --- CTaskSimpleJump ----------------------------------------------------------------------

void JumpFinishCallback::operator()(AnimBlendAssociation&) const {
    task->anim = nullptr;
    task->finished = true;
}

SimpleJump::~SimpleJump() {
    if (anim) {
        anim->SetFinishCallback(nullptr); // CDefaultAnimCallback::DefaultAnimCB
    }
}

bool SimpleJump::MakeAbortable(Context&, int priority, const Event*) {
    if (anim) {
        anim->flags = static_cast<std::uint16_t>(anim->flags | kAnimBlendAutoRemove);
        anim->blendDelta = -4.0f;
    }
    return priority == kAbortImmediate;
}

bool SimpleJump::ProcessPed(Context& c) {
    if (!finished) {
        if (!anim) {
            if (!StartLaunchAnim(c)) {
                launchAnimStarted = false;
                return true;
            }
            launchAnimStarted = true;
        }
        return finished;
    }
    // Outside (CGame::currArea == 0) the player, or a ped told to climb, looks for a ledge.
    if ((IsPlayer(c.ped) || canClimb) && c.in.climb.currArea == 0) {
        climbEntity = TestForClimb(c, *this, climbPos, climbAngle, climbSurface, true);
    }
    if (climbEntity < 0) {
        CheckIfJumpBlocked(c);
    }
    if (!blocked) {
        Launch(c);
    }
    // A blocked player adds CEventSoundQuiet(ped, 45) to the global event group (not ported).
    return true;
}

bool SimpleJump::CheckIfJumpBlocked(Context& c) {
    PedPhysicsState& ped = c.ped;
    if ((ped.entityFlags & PedEntityFlag::kIsStuck) != 0 || c.in.currentEventType == kEventStuckInAir) {
        return false;
    }
    ColModel& col = c.physics.PedColModel();
    const Vector3& f = ped.matrix.forward;
    const Vector3& p = ped.matrix.position;
    const float fx = f.x * 0.25f, fy = f.y * 0.25f, fz = f.z * 0.25f;
    const Vector3 centre{fx + p.x, fy + p.y, fz + p.z + col.spheres[2].centre.z + 0.25f};
    CollisionWorld::Query query;
    query.buildings = true;
    query.vehicles = true;
    query.objects = true;
    climbJump = c.physics.World().TestSphereAgainstWorld(centre, 0.25f, -1, query) >= 0;

    const Vector3 saved = ped.matrix.position;
    ped.matrix.position = TransformPoint(ped.matrix, {0.0f, 0.0f, 0.75f});
    for (ColSphere& sphere : col.spheres) {
        sphere.radius = std::bit_cast<float>(0x3E99999Au); // 0.3
    }
    if (TestCollision(c, false)) {
        blocked = true;
    }
    ped.matrix.position = saved;
    for (ColSphere& sphere : col.spheres) {
        sphere.radius = std::bit_cast<float>(0x3EB33333u); // 0.35
    }
    return blocked;
}

void SimpleJump::Launch(Context& c) {
    PedPhysicsState& ped = c.ped;
    float horizontal = 0.1f;
    if (const AnimBlendAssociation* sprint = Get(c, jump_anim::Sprint)) {
        horizontal = (0.22f - 0.17f) * sprint->blendAmount + 0.17f;
    } else if (const AnimBlendAssociation* run = Get(c, jump_anim::Run)) {
        horizontal = (0.17f - 0.1f) * run->blendAmount + 0.1f;
    }
    float force = 4.5f;
    if (IsPlayer(ped) || highJump) {
        force = 8.5f;
    }
    if (c.in.hasPlayerData) {
        horizontal = c.in.statModifier * horizontal;
        force = c.in.statModifier * force;
    }
    if (c.in.megaJumpCheat && IsPlayer(ped)) {
        force = force * 10.0f;
    }
    ApplyMoveForce(ped, 0.0f, 0.0f, force);
    if (climbJump) {
        ped.moveSpeed.x = 0.0f;
        ped.moveSpeed.y = 0.0f;
    } else {
        const float squared = ped.moveSpeed.x * ped.moveSpeed.x + ped.moveSpeed.y * ped.moveSpeed.y;
        // 0x679CBB: against the square of the launch speed (gta-reversed: the speed itself). A
        // ped standing on an object (m_standingOnEntity) always gets it, plus the object's speed.
        if ((horizontal * horizontal > squared || ped.standingOnEntity >= 0) && climbEntity < 0) {
            if (ped.standingOnEntity >= 0) {
                const Vector3& carrier = pedphys::PhysicalMoveSpeed(c.physics, ped.standingOnEntity);
                ped.moveSpeed.x = carrier.x - SinTimes(ped.currentRotation, horizontal);
                ped.moveSpeed.y = CosTimes(ped.currentRotation, horizontal) + carrier.y;
            } else {
                ped.moveSpeed.x = -SinTimes(ped.currentRotation, horizontal);
                ped.moveSpeed.y = CosTimes(ped.currentRotation, horizontal);
            }
        }
    }
    ped.pedFlags[0] = (ped.pedFlags[0] & ~kStanding) | kInTheAir;
    if (climbEntity < 0) {
        if (climbJump) {
            if (AnimBlendAssociation* a = Blend(c, jump_anim::ClimbJump, 8.0f)) {
                a->flags = static_cast<std::uint16_t>(a->flags | kAnimFinishAutoRemove);
            }
        } else {
            Blend(c, jump_anim::JumpGlide, 8.0f);
        }
    }
    // bDoBloodyFootprints: blood stains under both feet (0x679D63..0x67A00E), sa::JumpBloodyFootprints
    // with the feet's bone positions, which the host has.
    c.jumpLaunched = true;
}

bool SimpleJump::StartLaunchAnim(Context& c) {
    PedPhysicsState& ped = c.ped;
    anim = Get(c, jump_anim::JumpLaunch);
    if (!anim) {
        anim = Get(c, jump_anim::JumpLaunchR);
    }
    if (anim) {
        return false;
    }
    if (c.physics.Surfaces().IsSteepSlope(ped.contactSurface)) {
        const Vector3& f = ped.matrix.forward;
        const Vector3& n = ped.groundNormal;
        const float dot = f.z * n.z + f.y * n.y + f.x * n.x;
        if (dot < 0.0f) {
            c.slopePitch = true;
            return false;
        }
    } else if (IsPlayer(ped) && !c.in.allowedInThisDirection) {
        c.slopePitch = true;
        return false;
    }
    AnimBlendAssociation* move = Get(c, jump_anim::Sprint);
    if (!move || move->blendAmount < 0.3f) {
        move = Get(c, jump_anim::Run);
    }
    if (!move || move->blendAmount < 0.3f) {
        move = Get(c, jump_anim::Walk);
    }
    float phase = 0.0f;
    if (move && move->blendAmount > 0.3f) {
        phase = move->currentTime / move->hierarchy->totalTime + 0.367f;
        if (phase > 1.0f) {
            phase = phase - 1.0f;
        }
    }
    anim = Blend(c, phase < 0.5f ? jump_anim::JumpLaunch : jump_anim::JumpLaunchR, 8.0f);
    if (!anim) {
        return false; // the exe would dereference a missing clip
    }
    if (c.in.hasPlayerData) {
        anim->speed = c.in.statModifier;
    }
    anim->SetFinishCallback(JumpFinishCallback{this});
    c.player.aimingRotation = ped.currentRotation;
    return true;
}

// --- CTaskSimpleHitHead -------------------------------------------------------------------

void HitHeadFinishCallback::operator()(AnimBlendAssociation&) const {
    task->anim = nullptr;
    task->finished = true;
}

HitHead::~HitHead() {
    if (anim) {
        anim->SetFinishCallback(nullptr);
    }
}

bool HitHead::MakeAbortable(Context&, int priority, const Event*) {
    if (priority == kAbortUrgent || priority == kAbortImmediate) {
        if (anim) {
            anim->blendDelta = -4.0f;
            anim->SetFinishCallback(nullptr);
            anim = nullptr;
        }
        finished = true;
        return true;
    }
    if (anim) {
        anim->blendDelta = -4.0f;
    }
    return false;
}

bool HitHead::ProcessPed(Context& c) {
    if (finished) {
        return true;
    }
    if (!anim) {
        anim = Blend(c, jump_anim::HitWall, 8.0f);
        if (anim) {
            anim->SetFinishCallback(HitHeadFinishCallback{this});
        }
    }
    return finished;
}

// --- CTaskSimpleInAir ---------------------------------------------------------------------

InAir::InAir(bool jumpGlide, bool fallGlide, bool climbJump, std::uint32_t now)
    : flags(static_cast<std::uint8_t>((jumpGlide ? 1 : 0) | (fallGlide ? 2 : 0) | (climbJump ? 4 : 0))),
      timerStart(now), timerInterval(500), timerStarted(true) {}

void InAirDeleteCallback::operator()(AnimBlendAssociation& association) const {
    if (task && task->anim && task->anim == &association) {
        task->anim = nullptr;
    }
}

InAir::~InAir() {
    if (anim) {
        anim->SetDeleteCallback(nullptr);
    }
}

bool InAir::MakeAbortable(Context& c, int priority, const Event* event) {
    bool abort = priority == kAbortImmediate;
    if (priority == kAbortUrgent) {
        // Drowning, a script command of priority 71 (type 0x20) or EVENT_STUCK_IN_AIR (0x5D).
        abort = (c.ped.pedFlags[1] & PedFlag::kIsDrowning) != 0 ||
            (event && ((event->type == 0x20 && event->priority == 0x47) || event->type == 0x5D));
    }
    if (!abort) {
        return false;
    }
    if (anim) {
        anim->blendDelta = -8.0f;
        anim->flags = static_cast<std::uint16_t>(anim->flags | kAnimBlendAutoRemove);
        anim->SetFinishCallback(nullptr);
        anim = nullptr;
    }
    c.ped.pedFlags[0] &= ~kInTheAir;
    return true;
}

bool InAir::ProcessPed(Context& c) {
    PedPhysicsState& ped = c.ped;
    const Vector3 origin = ped.matrix.position;
    const float distance = origin.z - 4.0f;
    if (timerStarted) {
        if (timerStopped) {
            timerStart = c.in.timeInMilliseconds;
            timerStopped = false;
        }
        if (c.in.timeInMilliseconds >= timerStart + timerInterval && ped.pedState != kPedStateAbseil &&
            ped.moveSpeed.z * 50.0f <= -20.0f) {
            // CPed::Say: CTX_GLOBAL_PAIN_CJ_HIGH_FALL for the player, CTX_GLOBAL_PAIN_ON_FIRE otherwise.
            c.said = IsPlayer(ped) ? 0x166 : 0x15A;
            timerStarted = false;
        }
    }
    if (!anim) {
        ped.pedFlags[0] |= kInTheAir;
        if (JumpGlide()) {
            anim = Get(c, jump_anim::JumpGlide);
            if (!anim) {
                anim = Get(c, jump_anim::ClimbJump);
            }
            if (!anim || (anim->blendAmount < 1.0f && anim->blendDelta <= 0.0f)) {
                Blend(c, jump_anim::JumpGlide, 4.0f); // not kept (0x680743)
            }
        } else if (FallGlide()) {
            if (ped.moveSpeed.z <= 0.0f) {
                anim = Blend(c, jump_anim::FallGlide, 4.0f);
                if (anim) {
                    anim->SetDeleteCallback(InAirDeleteCallback{this});
                    anim->blendDelta = 0.5f;
                    anim->blendAmount = 1.0f;
                }
            }
        } else {
            anim = Get(c, jump_anim::ClimbJump);
            if (!anim || (anim->blendAmount < 1.0f && anim->blendDelta <= 0.0f)) {
                anim = Blend(c, jump_anim::FallGlide, 4.0f);
            }
        }
        if (anim) {
            anim->SetDeleteCallback(InAirDeleteCallback{this});
        }
    }

    const bool standing = (ped.pedFlags[0] & kStanding) != 0;
    if (anim && anim->animId == jump_anim::ClimbJump && !standing && anim->hierarchy->totalTime > anim->currentTime &&
        (anim->blendAmount >= 1.0f || anim->blendDelta > 0.0f)) {
        ApplyMoveForce(ped, 0.0f, 0.0f, c.in.timeStep * ped.mass * 0.35f * 0.008f);
        return ClimbTest(c);
    }
    const float vz = ped.moveSpeed.z;
    const bool rising = vz > 0.0f || std::isnan(vz) ||
        (!FallGlide() && (ped.pedState == kPedStateDie || ped.pedState == kPedStateDead));
    if (rising) {
        if (!FallGlide() && parent && parent->parent && parent->parent->Type() == task_type::ComplexJump) {
            const Vector3& f = ped.matrix.forward;
            const Vector3& v = ped.moveSpeed;
            const float forward = v.z * f.z + v.y * f.y + v.x * f.x;
            const float maximum = 0.1f * 0.5f;
            if (forward < maximum && processCounter < 1000) {
                const float k = (maximum - forward) * ped.mass;
                ApplyMoveForce(ped, k * f.x, k * f.y, k * f.z);
                // Sim-rate: this step's share of the 30 FPS frame's milliseconds.
                processCounter += static_cast<std::int32_t>(c.in.rate.FrameMs(
                    static_cast<std::uint32_t>(static_cast<std::int32_t>(c.in.timeStep * 0.02f * 1000.0f))));
            }
        }
        return ClimbTest(c);
    }
    if (vz < minZSpeed) {
        minZSpeed = vz;
    }
    bool stop = standing;
    ColPoint point{}; // an uninitialised stack CColPoint in the exe; read only when it lands anyway
    if (!stop) {
        CollisionWorld::Query query;
        query.buildings = true;
        query.vehicles = true;
        query.objects = true;
        std::int32_t entity = -1;
        stop = c.physics.World().ProcessVerticalLine(origin, distance, point, entity, query);
    }
    bool land = false;
    if (FallGlide()) {
        if (vz > 0.0f || std::isnan(vz) || !(vz > -0.05f)) {
            processCounter = 0;
        } else if (++processCounter > kMaxSlowFallFrames) {
            ped.pedFlags[0] |= kStanding;
            land = true;
        }
    }
    if (!land && stop) {
        land = true;
    }
    if (land) {
        if (ped.matrix.position.z - point.point.z < 1.3f || (ped.pedFlags[0] & kStanding) != 0 || c.in.attached) {
            if (anim && FallGlide()) {
                anim->blendDelta = -1000.0f;
                anim->flags = static_cast<std::uint16_t>(anim->flags | kAnimBlendAutoRemove);
                anim->SetFinishCallback(nullptr);
                anim = nullptr;
            }
            ped.pedFlags[0] &= ~kInTheAir;
            return true;
        }
        return ClimbTest(c);
    }
    if (ped.pedState == kPedStateAbseil) {
        return ClimbTest(c);
    }
    if (vz < -0.1f && anim && anim->animId != jump_anim::FallFall) {
        anim->SetDeleteCallback(nullptr);
        anim = Blend(c, jump_anim::FallFall, 4.0f);
        if (anim) {
            anim->SetDeleteCallback(InAirDeleteCallback{this});
        }
    }
    return ClimbTest(c); // 0x680A7A: the player looks for a ledge while gliding
}

// --- CTaskSimpleLand ----------------------------------------------------------------------

void LandFinishCallback::operator()(AnimBlendAssociation& association) const {
    if (task) {
        task->finished = true;
        task->anim = nullptr;
    }
    if (association.animId == jump_anim::JumpLand || association.animId == jump_anim::IdleTired) {
        association.blendDelta = -100.0f;
    }
}

Land::~Land() {
    if (anim) {
        anim->SetFinishCallback(nullptr);
    }
}

bool Land::MakeAbortable(Context& c, int priority, const Event*) {
    if (priority != kAbortImmediate) {
        return false;
    }
    if (anim) {
        anim->blendDelta = -1000.0f;
        anim->flags = static_cast<std::uint16_t>(anim->flags | kAnimBlendAutoRemove);
        anim->SetFinishCallback(nullptr);
        anim->SetDeleteCallback(nullptr);
        anim = nullptr;
    }
    c.ped.pedFlags[0] &= ~PedFlag::kIsLanding;
    return true;
}

bool Land::ProcessPed(Context& c) {
    PedPhysicsState& ped = c.ped;
    if (finished) {
        ped.pedFlags[0] &= ~PedFlag::kIsLanding;
        if (!noAnimation) {
            for (const std::int32_t id : {jump_anim::Walk, jump_anim::Run, jump_anim::Sprint}) {
                anim = Get(c, id);
                if (anim) {
                    anim->SetCurrentTime(0.0f);
                }
            }
            anim = nullptr;
        }
        return true;
    }
    if (!anim && !noAnimation) {
        anim = Blend(c, animId, 100.0f);
        if (anim) {
            anim->SetFinishCallback(LandFinishCallback{this});
        }
    }
    if (pedNotUpdated) {
        const Vector3& t = ped.turnSpeed;
        if (std::bit_cast<std::uint32_t>(ped.matrix.up.z) != 0x3F800000u || t.x != 0.0f || t.y != 0.0f ||
            t.z != 0.0f) {
            ped.turnSpeed = {};
            SetRotateZOnly(ped.matrix, ped.currentRotation);
        }
        ped.pedFlags[0] |= PedFlag::kIsLanding;
        // The exe dereferences m_pAnim here; a player's land without an animation would crash it.
        if (IsPlayer(ped) && anim) {
            if (ped.moveState == kMoveSprint && c.pad && c.pad->GetSprint()) {
                anim->speed = 2.0f;
            }
            if (animId != jump_anim::IdleTired) {
                anim->speed = c.in.statModifier * anim->speed;
            }
        }
        pedNotUpdated = false;
        if (noAnimation) {
            finished = true;
        }
    }
    return false;
}

}

namespace sa {

float JumpStatModifier(float fat, float muscle) {
    const float x = (fat - 200.0f) / (1000.0f - 200.0f);
    const float clamped = 0.0f > x ? 0.0f : x; // 0x420800 with 0 and x
    float result = clamped * -0.2f + 1.0f;
    result = result + (muscle - 50.0f) * -0.1f / (1000.0f - 50.0f);
    return result < 0.8f ? 0.8f : result;
}

}

namespace sa {

// CPhysical::TestCollision (0x54DEC0): CheckCollision with bForceHitReturnFalse and
// bSkipLineCol, the ped not using collision, the matrix restored afterwards.
bool TestPedCollision(PedPhysicsWorld& world, PedPhysicsState& ped, bool applySpeed) {
    const Matrix saved = ped.matrix;
    ped.physicalFlags |= PedPhysicalFlag::kForceHitReturnFalse | PedPhysicalFlag::kSkipLineCol;
    const std::uint32_t uses = ped.entityFlags & PedEntityFlag::kUsesCollision;
    ped.entityFlags &= ~PedEntityFlag::kUsesCollision;
    bool testBlocked = false;
    if ((ped.pedFlags[2] & PedFlag::kTestForBlockedPositions) != 0) {
        ped.pedFlags[2] &= ~PedFlag::kTestForBlockedPositions;
        testBlocked = true;
    }
    pedphys::Context physics{world, ped};
    if (applySpeed) {
        pedphys::ApplySpeed(physics);
    }
    const bool hit = pedphys::CheckCollision(physics);
    ped.entityFlags = (ped.entityFlags & ~PedEntityFlag::kUsesCollision) | uses;
    ped.physicalFlags &= 0xFFFEEFFFu;
    ped.matrix = saved;
    if (testBlocked) {
        ped.pedFlags[2] |= PedFlag::kTestForBlockedPositions;
    }
    return hit;
}

}
