// CTaskSimpleClimb from the gta_sa.exe 1.0 US disassembly: ProcessPed (0x680DC0), StartAnim
// (0x67DBE0), MakeAbortable (0x67A280), TestForStandUp/Vault (0x680570, 0x6804D0), the camera
// hooks (0x67A390, 0x67A5D0), and the climb branches of the jump tasks: CTaskSimpleInAir's
// ledge test (0x680A7A) and CTaskComplexInAirAndLand::ControlSubTask (0x67D230).
#include "PedClimbInternal.h"

#include "PedClimbMath.h"
#include "PedPhysicsInternal.h"

#include <bit>
#include <cmath>

namespace sa::jumptask {

std::int32_t ScanToGrab(Context& c, Task& task, Vector3& outPos, float& outAngle, std::uint8_t& outSurface,
                        bool launch, bool standUp, bool vault, const Vector3* pedPosition);

namespace {

using namespace climbmath;

constexpr std::uint32_t kStanding = PedFlag::kIsStanding;
constexpr std::uint32_t kWasStanding = PedFlag::kWasStanding;
constexpr std::int32_t kPedStateDie = 0x36, kPedStateDead = 0x37;

AnimBlendAssociation* Blend(Context& c, std::int32_t animId, float delta) {
    return c.anims.BlendAnimation(c.clump, 0, animId, delta); // ANIM_GROUP_DEFAULT
}

// CPad::GetJump (0x540750) and GetExitVehicle (0x5400D0).
bool GetJump(const PadInput& pad) {
    return pad.disablePlayerControls == 0 && !pad.disablePlayerJump && pad.newState.buttonSquare != 0;
}
bool GetExitVehicle(const PadInput& pad, const PedClimbInputs& in) {
    if (pad.disablePlayerControls != 0 || in.disablePlayerEnterCar) {
        return false;
    }
    switch (pad.mode) {
    case 0: case 1: case 3: return pad.newState.buttonTriangle != 0;
    case 2: return pad.newState.leftShoulder1 != 0;
    default: return false;
    }
}

// The starting height: hanging (GRAB) when the handhold is at least limit above the ped's
// origin, else straight to pulling up (PULLUP).
std::int8_t GrabHeight(float handZ, float pedZ, float limit) {
    return handZ - pedZ < limit ? climb_height::PullUp : climb_height::Grab;
}

}

// --- CTaskSimpleClimb ---------------------------------------------------------------------

void ClimbDeleteCallback::operator()(AnimBlendAssociation&) const {
    task->anim = nullptr;
}

Climb::~Climb() {
    if (anim) {
        anim->SetDeleteCallback(nullptr);
    }
}

void Climb::Handhold(Context& c, Vector3& pos, float& angle) const {
    pos = handholdPos;
    angle = handholdHeading;
    climbmath::Handhold(c.physics.World(), entity, pos, angle);
}

bool Climb::MakeAbortable(Context& c, int, const Event* event) {
    // 0x67A28A: an event below priority 71 does not stop a living ped's climb (the port keeps no
    // health: peds are alive). CEventInAir has priority 61.
    if (event && event->priority < 71) {
        return false;
    }
    if (anim) {
        anim->blendDelta = -4.0f;
        anim->SetDeleteCallback(nullptr);
        anim = nullptr;
    }
    c.ped.moveSpeed = {0.0f, 0.0f, std::bit_cast<float>(0xBD4CCCCDu)}; // -0.05
    finished = true;
    return true;
}

bool Climb::TestForStandUp(Context& c, const Vector3& point, float angle) {
    const Vector3 at = Offset(point, angle, kAtEdgeHorz, kAtEdgeVert);
    Vector3 pos{};
    float a{};
    std::uint8_t s{};
    return ScanToGrab(c, *this, pos, a, s, false, true, false, &at) < 0;
}

bool Climb::TestForVault(Context& c, const Vector3& point, float angle) {
    const Vector3 at = Offset(point, angle, kAtEdgeHorz, kAtEdgeVert);
    // A vehicle is never vaulted (the world holds none).
    Vector3 pos{};
    float a{};
    std::uint8_t s{};
    return ScanToGrab(c, *this, pos, a, s, false, false, true, &at) < 0;
}

void Climb::StartAnim(Context& c) {
    AnimBlendAssociation* next = anim;
    switch (heightForAnim) {
    case climb_height::Grab:
        if (anim) {
            anim->SetDeleteCallback(nullptr);
            next = Blend(c, climb_anim::ClimbIdle, 4.0f);
        } else {
            next = Blend(c, climb_anim::ClimbJump, 8.0f);
        }
        heightForPos = climb_height::Grab;
        changePosition = false;
        break;
    case climb_height::PullUp:
        if (heightForPos == climb_height::NotReady) {
            // Low enough to stand up from the start: the stand clip waits, stopped.
            heightForAnim = climb_height::StandUp;
            heightForPos = climb_height::StandUp;
            next = Blend(c, climb_anim::ClimbStand, 4.0f);
            if (next) {
                next->flags = static_cast<std::uint16_t>(next->flags & ~kAnimPlaying);
            }
        } else {
            if (anim) {
                anim->SetDeleteCallback(nullptr);
            }
            next = Blend(c, climb_anim::ClimbPull, 1000.0f);
            heightForPos = climb_height::PullUp;
        }
        changePosition = false;
        break;
    case climb_height::StandUp:
        if (anim) {
            anim->SetDeleteCallback(nullptr);
        }
        next = Blend(c, climb_anim::ClimbStand, 1000.0f);
        changePosition = true;
        break;
    case climb_height::Vault: {
        if (anim) {
            anim->SetDeleteCallback(nullptr);
        }
        const bool fromStand = anim && anim->animId == climb_anim::ClimbStand;
        next = Blend(c, climb_anim::ClimbJumpB, fromStand ? 16.0f : 1000.0f);
        changePosition = true;
        break;
    }
    case climb_height::Finished:
    case climb_height::FinishedVault:
        c.anims.BlendAnimation(c.clump, c.in.climb.animGroup, climb_anim::Idle, 1000.0f);
        c.ped.moveState = 1; // SetMoveState(PEDMOVE_STILL); CPlayerPed::SetMoveAnim (0x609490) is empty
        c.player.moveState = PedMoveState::Still;
        if (c.in.hasPlayerData) {
            c.player.moveBlendRatio = 0.0f;
        }
        if (anim) {
            anim->SetDeleteCallback(nullptr);
        }
        next = Blend(c, heightForAnim == climb_height::FinishedVault ? climb_anim::ClimbJump2Fall
                                                                     : climb_anim::ClimbStandFinish, 1000.0f);
        changePosition = true;
        break;
    default:
        return; // 0x67DD9D: m_bChangeAnimation stays
    }
    anim = next;
    changeAnimation = false;
    if (anim) {
        anim->SetDeleteCallback(ClimbDeleteCallback{this});
        const std::int32_t id = anim->animId;
        if (c.in.hasPlayerData && (anim->flags & kAnimPlaying) != 0 &&
            (id == climb_anim::ClimbPull || id == climb_anim::ClimbStand || id == climb_anim::ClimbJumpB)) {
            anim->speed = c.in.climb.speedModifier;
        }
    }
}

bool Climb::ProcessPed(Context& c) {
    PedPhysicsState& ped = c.ped;
    PedPhysicsWorld& physics = c.physics;
    if (finished) {
        // m_pEntityIgnoredCollision is only set for vehicles.
        ped.climbTaskHeight = -1;
        return true;
    }
    bool object = false;
    if (entity >= 0) {
        object = physics.World().KindAt(entity) == CollisionWorld::EntityKind::Object;
    }
    if (entity < 0 ||
        (object && (physics.Object(entity).entityFlags & (PedEntityFlag::kIsStatic | PedEntityFlag::kIsStaticWaitingForCollision)) == 0 &&
         (physics.Object(entity).physicalFlags & PedPhysicalFlag::kDisableCollisionForce) == 0)) {
        MakeAbortable(c, kAbortUrgent, nullptr); // the ledge started moving
        ped.climbTaskHeight = -1;
        return true;
    }
    if (!anim || changeAnimation) {
        StartAnim(c);
        // StartSpeech (0x67A320): CJ strains on a pull-up and exhales standing up.
        if (IsPlayer(ped)) {
            if (heightForAnim == climb_height::PullUp) {
                c.said = 0x162;
            } else if (heightForAnim == climb_height::StandUp) {
                c.said = 0x163;
            }
        }
    }
    Vector3 hand;
    float angle;
    Handhold(c, hand, angle);
    bool newHeight = false;
    if (changePosition && anim && anim->blendAmount == 1.0f) {
        newHeight = true;
        changePosition = false;
        heightForPos = heightForAnim;
    }
    bool toPad = false;
    if (heightForPos > climb_height::NotReady) {
        float h = 0.0f, v = 0.0f; // 0x680FD0 reads an unset local for heights above 6
        switch (heightForPos) {
        case climb_height::Grab: case climb_height::PullUp: h = kHangingHorz; v = kHangingVert; break;
        case climb_height::StandUp: case climb_height::Vault: h = kAtEdgeHorz; v = kAtEdgeVert; break;
        case climb_height::Finished: h = kStandUpHorz; v = kStandUpVert; break;
        case climb_height::FinishedVault: h = kVaultHorz; v = kVaultVert; break;
        default: break;
        }
        const Vector3 target = Offset(hand, angle, h, v);
        const Vector3& p = ped.matrix.position;
        const float dz = target.z - p.z, dy = target.y - p.y, dx = target.x - p.x;
        const float squared = (dx * dx + dy * dy) + dz * dz;
        Vector3 carrier{};
        if (object) {
            const PedPhysicsObject& o = physics.Object(entity);
            if ((o.entityFlags & (PedEntityFlag::kIsStatic | PedEntityFlag::kIsStaticWaitingForCollision)) == 0) {
                const Matrix& m = physics.World().BuildingAt(entity).matrix;
                carrier = pedphys::ObjectSpeed(o, m, {target.x - m.position.x, target.y - m.position.y,
                                                      target.z - m.position.z});
            }
        }
        if (newHeight) {
            ped.matrix.position = target;
            ped.moveSpeed = carrier;
        } else if (!(squared < 0.1f)) {
            // Far from the pose: a quarter of the way per frame, at most 0.2 per step.
            ped.pedFlags[0] &= ~kStanding;
            const float inverse = 1.0f / c.in.timeStep;
            Vector3 speed{dx * 0.25f * inverse, dy * 0.25f * inverse, dz * 0.25f * inverse};
            const float length = std::sqrt((speed.x * speed.x + speed.y * speed.y) + speed.z * speed.z);
            if (length > 0.2f) {
                const float k = 0.2f / length;
                speed = {k * speed.x, k * speed.y, k * speed.z};
            }
            ped.moveSpeed = {speed.x + carrier.x, speed.y + carrier.y, speed.z + carrier.z};
            if (anim && ((anim->flags & kAnimPlaying) == 0 || anim->animId == climb_anim::ClimbIdle)) {
                // Sim-rate: this step's share of the 30 FPS frame's milliseconds (HighFpsFixes taskTimers).
                const auto step = static_cast<std::int32_t>(c.in.rate.FrameMs(
                    static_cast<std::uint32_t>(static_cast<std::int32_t>(c.in.timeStep * 0.02f * 1000.0f))));
                getToPosCounter = static_cast<std::uint16_t>(getToPosCounter + static_cast<std::uint16_t>(step));
                const auto counter = static_cast<std::int16_t>(getToPosCounter);
                if (counter > 1000 || (anim->animId == climb_anim::ClimbIdle && counter > 500)) {
                    // Cannot reach the pose: give up and push off the wall.
                    invalidClimb = true;
                    MakeAbortable(c, kAbortUrgent, nullptr);
                    const float k = ped.mass * -0.1f;
                    const Vector3& f = ped.matrix.forward;
                    ApplyMoveForce(ped, f.x * k, f.y * k, f.z * k);
                }
            }
            toPad = true;
        } else {
            ped.pedFlags[0] &= ~kStanding;
            const float inverse = 1.0f / c.in.timeStep;
            ped.moveSpeed = {dx * inverse + carrier.x, dy * inverse + carrier.y, dz * inverse + carrier.z};
            if (anim && (anim->flags & kAnimPlaying) == 0 && heightForAnim == climb_height::StandUp) {
                if (TestForVault(c, hand, angle)) {
                    heightForAnim = climb_height::Vault;
                    changeAnimation = true;
                } else {
                    anim->flags = static_cast<std::uint16_t>(anim->flags | kAnimPlaying);
                }
            }
            toPad = true;
        }
    }
    if (!toPad && newHeight &&
        (heightForPos == climb_height::Finished || heightForPos == climb_height::FinishedVault)) {
        finished = true;
        std::uint32_t flags = ped.pedFlags[0] & ~(PedFlag::kIsInTheAir | PedFlag::kIsLanding);
        const Vector3& f = ped.matrix.forward;
        if (heightForPos == climb_height::FinishedVault) {
            ped.moveSpeed = {f.x * 0.02f, f.y * 0.02f, f.z * 0.02f + -0.05f};
            flags = (flags & ~kStanding) | kWasStanding;
        } else {
            ped.moveSpeed = {f.x * 0.05f, f.y * 0.05f, f.z * 0.05f - 0.01f};
            flags |= kStanding | kWasStanding;
        }
        ped.pedFlags[0] = flags;
        // The player's CEventSoundQuiet(50) is not ported (events).
        if (anim) {
            anim->blendDelta = -8.0f;
        }
        ped.climbTaskHeight = -1;
        return true;
    }

    const PadInput* pad = IsPlayer(ped) ? c.pad : nullptr;
    if (anim && anim->blendAmount == 1.0f) {
        const float total = anim->hierarchy->totalTime;
        const float current = anim->currentTime;
        const auto advance = [&] {
            ++heightForAnim;
            changeAnimation = true;
        };
        switch (anim->animId) {
        case climb_anim::ClimbJump: {
            const float end = anim->timeStep + current;
            if (total < end || total == end) {
                if (forceClimb || (pad && GetJump(*pad))) {
                    advance();
                }
                StartAnim(c);
            }
            break;
        }
        case climb_anim::ClimbIdle:
            if (forceClimb || !pad || GetJump(*pad)) {
                advance();
            }
            break;
        case climb_anim::ClimbPull:
        case climb_anim::ClimbStand:
            if (current == total) {
                advance();
            }
            break;
        case climb_anim::ClimbJumpB: {
            const float end = anim->timeStep + current;
            if (total < end || total == end) {
                advance();
            }
            break;
        }
        default:
            if (current == total && ((pad && pad->JumpJustDown()) || forceClimb)) {
                advance();
            }
            break;
        }
    }
    if (pad && GetExitVehicle(*pad, c.in.climb)) {
        MakeAbortable(c, kAbortUrgent, nullptr);
    } else if ((heightForPos == climb_height::StandUp || heightForPos == climb_height::Vault) && anim &&
               (anim->flags & kAnimPlaying) != 0) {
        if (!TestForStandUp(c, hand, angle)) {
            MakeAbortable(c, kAbortUrgent, nullptr);
        }
    } else if (heightForAnim == climb_height::StandUp && heightForPos < climb_height::StandUp) {
        if (TestForVault(c, hand, angle)) {
            heightForAnim = climb_height::Vault;
        }
    }
    ped.aimingRotation = angle;
    ped.currentRotation = angle;
    c.player.aimingRotation = angle;
    c.player.currentRotation = angle;
    SetOrientationZ(ped.matrix, angle);
    ped.climbTaskHeight = heightForPos;
    return false;
}

// --- the camera hooks ---------------------------------------------------------------------

void Climb::CameraTargetPos(PedPhysicsWorld& physics, Vector3& target) const {
    if (!anim) {
        return;
    }
    const float t = anim->currentTime / anim->hierarchy->totalTime;
    float h, v;
    switch (anim->animId) {
    case climb_anim::FallGlide:
    case climb_anim::ClimbJump2Fall:
        h = kVaultHorz;
        v = kVaultVert;
        break;
    case climb_anim::ClimbPull: {
        const float a = kAtEdgeHorz * t, b = kAtEdgeVert * t, u = 1.0f - t;
        h = kHangingHorz * u + a;
        v = u * kHangingVert + b;
        break;
    }
    case climb_anim::ClimbStand: {
        const float a = kStandUpHorz * t, b = kStandUpVert * t, u = 1.0f - t;
        h = kAtEdgeHorz * u + a;
        v = u * kAtEdgeVert + b;
        break;
    }
    case climb_anim::ClimbStandFinish:
        h = kStandUpHorz;
        v = kStandUpVert;
        break;
    case climb_anim::ClimbJumpB: {
        const float a = kVaultHorz * t, b = kVaultVert * t, u = 1.0f - t;
        h = kAtEdgeHorz * u + a;
        v = u * kAtEdgeVert + b;
        break;
    }
    default:
        return;
    }
    Vector3 hand = handholdPos;
    float angle = handholdHeading;
    climbmath::Handhold(physics.World(), entity, hand, angle);
    target = Offset(hand, angle, h, v);
}

void Climb::CameraStickModifier(PedPhysicsWorld& physics, const PedPhysicsState& ped, float& alpha, float& beta,
                                float& stickAlpha, float& stickBeta) {
    if (!anim) {
        return;
    }
    if (anim->animId == climb_anim::ClimbJumpB) {
        if (fallAfterVault < 0) {
            // How far the ped will drop on the far side, once (0x67A5ED).
            Vector3 hand = handholdPos;
            float angle = handholdHeading;
            climbmath::Handhold(physics.World(), entity, hand, angle);
            const Vector3 pos = Offset(hand, angle, kVaultHorz, kVaultVert);
            CollisionWorld::Query query;
            query.buildings = true;
            query.vehicles = true;
            query.objects = true;
            ColPoint point{};
            std::int32_t hit = -1;
            if (physics.World().ProcessVerticalLine(pos, pos.z - 3.0f, point, hit, query)) {
                float drop = pos.z - point.point.z - 1.0f;
                if (0.0f > drop) {
                    drop = 0.0f;
                }
                fallAfterVault = static_cast<std::int8_t>(static_cast<std::int32_t>(drop * 10.0f));
            } else {
                fallAfterVault = 20;
            }
        }
        const float d = fallAfterVault > 8 ? std::bit_cast<float>(0xBF19999Au) : std::bit_cast<float>(0xBDCCCCCDu);
        if (d < alpha) {
            float s = (alpha - d) * -0.05f;
            if (s < -0.05f) {
                s = -0.05f;
            }
            stickAlpha = s;
        }
    } else if (anim->animId == climb_anim::ClimbIdle) {
        // Keep the camera within a quarter turn of the ped's back while hanging.
        constexpr float kPi = std::bit_cast<float>(0x40490FDBu), kTwoPi = std::bit_cast<float>(0x40C90FDBu),
                        kHalfPi = std::bit_cast<float>(0x3FC90FDBu), kHalfPiAnd = std::bit_cast<float>(0x3FE2A975u);
        float h = static_cast<float>(Heading(ped.matrix) - static_cast<double>(kHalfPi));
        if (h > beta + kPi) {
            h = h - kTwoPi;
        } else if (h < beta - kPi) {
            h = h + kTwoPi;
        }
        const float limit = std::bit_cast<float>(0x3CA3D70Au); // 0.02
        if (h > beta + kHalfPiAnd) {
            stickBeta = limit;
        } else if (h > beta + kHalfPi) {
            if (stickBeta < 0.0f) {
                stickBeta = 0.0f;
            }
        } else {
            const float m = beta - kHalfPi;
            if (h < m - 0.2f) {
                stickBeta = -limit;
            } else if (h < m) {
                if (stickBeta > 0.0f) {
                    stickBeta = 0.0f;
                }
            }
        }
    }
}

// --- CTaskSimpleInAir and CTaskComplexInAirAndLand ----------------------------------------

bool InAir::ClimbTest(Context& c) {
    PedPhysicsState& ped = c.ped;
    if (!JumpGlide() || climbEntity >= 0 || ped.pedState == kPedStateDie || ped.pedState == kPedStateDead ||
        !IsPlayer(ped) || c.in.climb.currArea != 0) {
        return false;
    }
    const Vector3& v = ped.moveSpeed;
    if (!(v.z > -0.2f) || !(std::sqrt(v.x * v.x + v.y * v.y) > 0.05f)) {
        return false;
    }
    InAirAndLand* owner = nullptr;
    if (parent && parent->Type() == task_type::InAirAndLand) {
        owner = static_cast<InAirAndLand*>(parent);
        if (owner->invalidClimb) {
            return false;
        }
    }
    climbEntity = TestForClimb(c, *this, climbPos, climbAngle, climbSurface, false);
    if (climbEntity < 0 && climbAngle < -1000.0f && owner) {
        owner->invalidClimb = true;
    }
    return false;
}

std::unique_ptr<Task> InAirAndLand::ControlSubTask(Context& c) {
    if (usingFallGlide || !sub || sub->Type() != task_type::SimpleInAir || invalidClimb) {
        return nullptr;
    }
    const auto& inAir = static_cast<const InAir&>(*sub);
    if (inAir.climbEntity < 0) {
        return nullptr;
    }
    // 0x67D2A4: CTaskSimpleClimb::ms_fMinForStretchGrab - 0.3.
    const std::int8_t height = GrabHeight(inAir.climbPos.z, c.ped.matrix.position.z, 1.4f - 0.3f);
    c.ped.climbTaskHeight = 0;
    return std::make_unique<Climb>(inAir.climbEntity, inAir.climbPos, inAir.climbAngle, inAir.climbSurface, height,
                                   false);
}

std::unique_ptr<Task> MakeJumpClimb(Context& c, const Task* sub, std::int32_t forceClimb) {
    if (!sub || sub->Type() != task_type::SimpleJump) {
        return std::make_unique<InAirAndLand>(true, false); // 0x67DB23
    }
    const auto& jump = static_cast<const SimpleJump&>(*sub);
    const std::int8_t height = GrabHeight(jump.climbPos.z, c.ped.matrix.position.z, 1.4f);
    c.ped.climbTaskHeight = 0;
    return std::make_unique<Climb>(jump.climbEntity, jump.climbPos, jump.climbAngle, jump.climbSurface, height,
                                   forceClimb == force_climb::Force);
}

}

namespace sa {

using namespace jumptask;

struct PedClimbAccess {
    static Task* Leaf(const PedJumpTask& task) {
        Task* t = task.root_.get();
        while (t && !t->IsSimple()) {
            Task* next = static_cast<Complex*>(t)->sub.get();
            if (!next) {
                return t;
            }
            t = next;
        }
        return t;
    }
    static Climb* ActiveClimb(const PedJumpTask* task) {
        if (!task) {
            return nullptr;
        }
        Task* leaf = Leaf(*task);
        return leaf && leaf->Type() == task_type::SimpleClimb ? static_cast<Climb*>(leaf) : nullptr;
    }
    static const Complex* Root(const PedJumpTask& task) { return task.root_.get(); }
};

PedClimbTaskState ClimbTaskState(const PedJumpTask& task) {
    PedClimbTaskState s;
    for (const Task* t = PedClimbAccess::Root(task); t;) {
        switch (t->Type()) {
        case task_type::SimpleJump: {
            const auto& j = static_cast<const SimpleJump&>(*t);
            s.jumpEntity = j.climbEntity;
            s.jumpPos = j.climbPos;
            s.jumpAngle = j.climbAngle;
            s.jumpSurface = j.climbSurface;
            break;
        }
        case task_type::SimpleInAir: {
            const auto& a = static_cast<const InAir&>(*t);
            s.inAir = true;
            s.inAirEntity = a.climbEntity;
            s.inAirPos = a.climbPos;
            s.inAirAngle = a.climbAngle;
            s.inAirSurface = a.climbSurface;
            break;
        }
        case task_type::SimpleClimb: {
            const auto& k = static_cast<const Climb&>(*t);
            s.climbing = true;
            s.finished = k.finished;
            s.changeAnimation = k.changeAnimation;
            s.changePosition = k.changePosition;
            s.forceClimb = k.forceClimb;
            s.invalidClimb = k.invalidClimb;
            s.heightForAnim = k.heightForAnim;
            s.heightForPos = k.heightForPos;
            s.surface = k.surface;
            s.fallAfterVault = k.fallAfterVault;
            s.handholdHeading = k.handholdHeading;
            s.handholdPos = k.handholdPos;
            s.entity = k.entity;
            s.getToPosCounter = k.getToPosCounter;
            s.anim = k.anim;
            break;
        }
        default:
            break;
        }
        t = t->IsSimple() ? nullptr : static_cast<const Complex*>(t)->sub.get();
    }
    return s;
}

bool PedClimbActive(const PedJumpTask* task) {
    return PedClimbAccess::ActiveClimb(task) != nullptr;
}

bool IsClimbDeleteCallback(const AnimBlendAssociation& association) {
    return association.callback && association.callback.target<ClimbDeleteCallback>() != nullptr;
}

void PedClimbCameraHooks::ClimbCameraTargetPos(Vector3& target) {
    target = ped_.matrix.position;
    if (Climb* climb = PedClimbAccess::ActiveClimb(task_)) {
        climb->CameraTargetPos(physics_, target);
    }
}

void PedClimbCameraHooks::ClimbCameraStickModifier(float& alpha, float& beta, float& stickAlpha, float& stickBeta) {
    if (Climb* climb = PedClimbAccess::ActiveClimb(task_)) {
        climb->CameraStickModifier(physics_, ped_, alpha, beta, stickAlpha, stickBeta);
    }
}

}
