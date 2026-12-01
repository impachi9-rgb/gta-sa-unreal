#include "ObjectPhysicsInternal.h"

#include "Placement.h"

#include <bit>

// Ported from the gta_sa.exe 1.0 US disassembly; the game thread runs the x87 unit at
// single precision, so every operation rounds to float in the order written here.
namespace sa {
namespace {

using namespace pedphys;

constexpr float kCeilingNone = std::bit_cast<float>(0x47C34FFFu); // 99999.99, 0x5E9001
constexpr float kSteepSlopeFall = std::bit_cast<float>(0xBA83126Fu); // -0.001, 0x5E1DEC

// CVector2D::Normalise (0x44E480): a zero vector becomes (1, y).
void Normalise2D(float& x, float& y) {
    const float squared = x * x + y * y;
    if (!(squared > 0.0f)) {
        x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    x = inverse * x;
    y = inverse * y;
}

// CPhysical::ApplyFriction() (0x5483D0) without the disable-Z (snooker) part.
void ApplyFrictionSpeeds(PedPhysicsState& ped) {
    ped.moveSpeed.x = ped.frictionMoveSpeed.x + ped.moveSpeed.x;
    ped.moveSpeed.y = ped.frictionMoveSpeed.y + ped.moveSpeed.y;
    ped.moveSpeed.z = ped.frictionMoveSpeed.z + ped.moveSpeed.z;
    ped.turnSpeed.x = ped.frictionTurnSpeed.x + ped.turnSpeed.x;
    ped.turnSpeed.y = ped.frictionTurnSpeed.y + ped.turnSpeed.y;
    ped.turnSpeed.z = ped.frictionTurnSpeed.z + ped.turnSpeed.z;
    ped.frictionMoveSpeed = {};
    ped.frictionTurnSpeed = {};
}

// CPhysical::ApplyGravity (0x542FE0) for a ped (no infinite mass).
void ApplyGravity(PedPhysicsState& ped, float timeStep) {
    if ((ped.physicalFlags & PedPhysicalFlag::kApplyGravity) == 0 ||
        (ped.physicalFlags & PedPhysicalFlag::kDisableMoveForce) != 0) {
        return;
    }
    if ((ped.physicalFlags & PedPhysicalFlag::kInfiniteMass) == 0 &&
        (ped.entityFlags & PedEntityFlag::kUsesCollision) != 0) {
        ped.moveSpeed.z = ped.moveSpeed.z - timeStep * 0.008f; // CEntity::GAME_GRAVITY (0x863984)
    }
}

// CPhysical::ApplyAirResistance (0x544C40) for a non-vehicle.
void ApplyAirResistance(PedPhysicsState& ped, float timeStep) {
    // The binary64 pow result stays on the x87 stack for each multiplication.
    if (ped.airResistance > 0.1f) {
        const double factor = PowDouble(ped.airResistance, timeStep);
        ped.moveSpeed = {MulPow(factor, ped.moveSpeed.x), MulPow(factor, ped.moveSpeed.y),
                         MulPow(factor, ped.moveSpeed.z)};
        ped.turnSpeed = {MulPow(factor, ped.turnSpeed.x), MulPow(factor, ped.turnSpeed.y),
                         MulPow(factor, ped.turnSpeed.z)};
        return;
    }
    const float drag = Magnitude(ped.moveSpeed) * ped.airResistance;
    const double factor = PowDouble(1.0f - drag, timeStep);
    ped.moveSpeed = {MulPow(factor, ped.moveSpeed.x), MulPow(factor, ped.moveSpeed.y),
                     MulPow(factor, ped.moveSpeed.z)};
    ped.turnSpeed = {ped.turnSpeed.x * 0.99f, ped.turnSpeed.y * 0.99f, ped.turnSpeed.z * 0.99f};
}

// The flag and record resets that CPhysical::ProcessControl and SkipPhysics share.
void ResetPhysicalFrame(PedPhysicsState& ped) {
    ped.entityFlags &= 0xFFFFEF97u; // has contacted, safe position, postponed, hit wall
    if (ped.status != 2) {          // STATUS_SIMPLE
        ped.numEntitiesCollided = 0;
        ped.pieceType = 0;
        ped.damageIntensity = 0.0f;
        ped.damageEntity = -1;
    }
}

// CPhysical::ProcessControl (0x5485E0) for a ped that is not attached.
void PhysicalProcessControl(PedPhysicsState& ped, float timeStep) {
    ResetPhysicalFrame(ped);
    if (ped.status == 2) {
        return;
    }
    ped.physicalFlags &= 0xBFFFFDFFu; // door hit end stop, on solid surface
    ApplyFrictionSpeeds(ped);
    ApplyGravity(ped, timeStep);
    ApplyAirResistance(ped, timeStep);
}

// CPhysical::SkipPhysics (0x5433B0) for a ped.
void SkipPhysics(PedPhysicsState& ped) {
    ResetPhysicalFrame(ped);
    if (ped.status == 2) {
        return;
    }
    ped.physicalFlags &= ~PedPhysicalFlag::kOnSolidSurface;
    ped.frictionTurnSpeed = {};
    ped.frictionMoveSpeed = {};
}

// CPed::UpdatePosition (0x5E1B10) for a ped that stands on a building, an object, a vehicle or
// nothing.
void UpdatePosition(PedPhysicsWorld& world, PedPhysicsState& ped, float timeStep) {
    if ((ped.pedFlags[0] & PedFlag::kIsStanding) == 0) {
        // 0x5E1B2D: with CTaskSimpleSwim (or a jet pack or swat rope task, not ported) the matrix
        // only takes the heading; other peds in the air keep it.
        if (ped.swimming) {
            SetRotateZOnly(ped.matrix, ped.currentRotation);
        }
        return;
    }
    SetRotateZOnly(ped.matrix, ped.currentRotation);
    float dx, dy;
    if (ped.standingOnEntity >= 0) {
        // 0x5E1CE1: the speed of the object or vehicle under the feet carries the ped
        // (CPhysical::GetSpeed at the stand offset), and its turn turns the ped.
        const objphys::Body support = objphys::PhysicalBody(world, ped.standingOnEntity);
        if (support.vehicle && !IsPlayer(ped) && support.vehicle->vehicleType == PedVehicleType::kBoat) {
            // 0x5E1BED: a non-player on a boat takes the boat's speed at its own position with
            // a centripetal term instead; not ported (the GetSpeed path runs).
            ++world.unportedResponses;
        }
        const Vector3 speed = objphys::GetSpeed(support, ped.standingOnOffset);
        dx = speed.x + ped.animMovingShiftX - ped.moveSpeed.x;
        dy = speed.y + ped.animMovingShiftY - ped.moveSpeed.y;
        ped.currentRotation = timeStep * support.turn->z + ped.currentRotation;
        ped.aimingRotation = timeStep * support.turn->z + ped.aimingRotation;
        // 0x5E1E6A: on an entity that is not attached and pushes back, the change of speed
        // is limited to 0.01 per step.
        const std::uint32_t flags = *support.physicalFlags;
        if ((flags & PedPhysicalFlag::kDisableCollisionForce) == 0 || (flags & PedPhysicalFlag::kCollidable) != 0) {
            const float length = std::sqrt(dy * dy + dx * dx);
            const float limit = timeStep * 0.01f;
            if (!(length <= limit)) {
                const float ratio = limit / length;
                dx = dx * ratio;
                dy = ratio * dy;
            }
        }
        ped.moveSpeed.x = dx + ped.moveSpeed.x;
        ped.moveSpeed.y = dy + ped.moveSpeed.y;
        return;
    }
    if (world.Surfaces().IsSteepSlope(ped.contactSurface) &&
        (ped.groundNormal.x != 0.0f || ped.groundNormal.y != 0.0f)) {
        float nx = ped.groundNormal.x, ny = ped.groundNormal.y;
        Normalise2D(nx, ny);
        ped.moveSpeed = {0.0f, 0.0f, kSteepSlopeFall};
        dx = nx * 0.02f + ped.animMovingShiftX;
        dy = ny * 0.02f + ped.animMovingShiftY;
        const float dot = ny * dy + nx * dx;
        if (dot < 0.0f) {
            dx = dx - nx * dot;
            dy = dy - dot * ny;
        }
    } else {
        dx = ped.animMovingShiftX - ped.moveSpeed.x;
        dy = ped.animMovingShiftY - ped.moveSpeed.y;
    }
    if ((ped.pedFlags[2] & PedFlag::kFallenDown) != 0) {
        const float length = std::sqrt(dy * dy + dx * dx);
        const float limit = timeStep * 0.01f;
        if (length > limit) {
            const float ratio = limit / length;
            dx = dx * ratio;
            dy = ratio * dy;
        }
    }
    ped.moveSpeed.x = dx + ped.moveSpeed.x;
    ped.moveSpeed.y = dy + ped.moveSpeed.y;
}

}

void Reorthogonalise(Matrix& m) {
    const Vector3 r = m.right, f = m.forward;
    const float a = r.y * f.z - f.y * r.z;
    const float b = f.x * r.z - r.x * f.z;
    const float cz = f.y * r.x - f.x * r.y;
    const float inverseUp = 1.0f / std::sqrt(cz * cz + b * b + a * a);
    const Vector3 u{a * inverseUp, inverseUp * b, inverseUp * cz};
    const float p = u.z * f.y - u.y * f.z;
    const float q = u.x * f.z - u.z * f.x;
    const float w = u.y * f.x - u.x * f.y;
    const float inverseRight = 1.0f / std::sqrt(w * w + q * q + p * p);
    const Vector3 right{p * inverseRight, q * inverseRight, w * inverseRight};
    m.forward = {right.z * u.y - right.y * u.z, right.x * u.z - right.z * u.x, right.y * u.x - right.x * u.y};
    m.right = right;
    m.up = u;
}

void SetRotateZOnly(Matrix& m, float heading) {
    const Matrix rotation = RotateZOnly(heading);
    m.right = rotation.right;
    m.forward = rotation.forward;
    m.up = rotation.up;
}

ColModel PedPhysicsWorld::MakePedColModel() {
    ColModel model;
    // 0x5BAC79 / 0x5BAC56: the box and the bounding sphere.
    model.boxMin = {std::bit_cast<float>(0xBEB33333u), std::bit_cast<float>(0xBEB33333u), -1.0f};
    model.boxMax = {std::bit_cast<float>(0x3EB33333u), std::bit_cast<float>(0x3EB33333u),
                    std::bit_cast<float>(0x3F733333u)};
    model.sphereCentre = {};
    model.sphereRadius = 1.0f;
    // 0x5BAB6A..0x5BABE8: legs, middle and head spheres, SURFACE_PED, pieces 0..2.
    const float radius = std::bit_cast<float>(0x3EB33333u);
    const std::uint32_t heights[3] = {0xBE4CCCCCu, 0x3E4CCCD0u, 0x3F19999Au};
    for (std::uint8_t piece = 0; piece < 3; ++piece) {
        model.spheres.push_back({{0.0f, 0.0f, std::bit_cast<float>(heights[piece])}, radius, {62, piece, 0xFF, 0}});
    }
    return model;
}

ColModel PedPhysicsWorld::MakePedColModel2() {
    ColModel model;
    // 0x5BAEF8 / 0x5BAF1B: the bounding sphere and the box, longer in front of the ped.
    model.boxMin = {std::bit_cast<float>(0xBEB33333u), std::bit_cast<float>(0xBEB33333u), -1.0f};
    model.boxMax = {std::bit_cast<float>(0x3EB33333u), std::bit_cast<float>(0x3F666666u),
                    std::bit_cast<float>(0x3F733333u)};
    model.sphereCentre = {};
    model.sphereRadius = 1.0f;
    // 0x5BACCB..0x5BAE94: CColSphere::Set(radius, centre, SURFACE_PED, piece, lighting 0xFF).
    struct Sphere {
        std::uint32_t radius, x, y, z;
        std::uint8_t piece;
    };
    static constexpr Sphere spheres[] = {
        {0x3EB33333u, 0u, 0u, 0xBE4CCCCCu, 0},          {0x3EB33333u, 0u, 0u, 0x3E4CCCD0u, 1},
        {0x3EB33333u, 0u, 0u, 0x3F19999Au, 2},          {0x3E051EB8u, 0x3E3851ECu, 0x3EB33333u, 0x3F400000u, 6},
        {0x3E051EB8u, 0x3E3851ECu, 0x3F000000u, 0x3F400000u, 6}, {0x3E051EB8u, 0xBE3851ECu, 0x3EB33333u, 0x3F400000u, 5},
        {0x3E051EB8u, 0xBE3851ECu, 0x3F000000u, 0x3F400000u, 5}, {0x3E4CCCCDu, 0u, 0x3F000000u, 0x3EE66668u, 8},
        {0x3EB33333u, 0u, 0x3F0CCCCDu, 0x3E4CCCD0u, 4}};
    for (const Sphere& s : spheres) {
        model.spheres.push_back({{std::bit_cast<float>(s.x), std::bit_cast<float>(s.y), std::bit_cast<float>(s.z)},
                                 std::bit_cast<float>(s.radius), {62, s.piece, 0xFF, 0}});
    }
    return model;
}

PedPhysicsWorld::PedPhysicsWorld(CollisionWorld& world, const SurfaceInfos& surfaces)
    : world_(world), surfaces_(surfaces), pedCol_(MakePedColModel()), pedCol2_(MakePedColModel2()) {
    // 0x5BABED..0x5BAC47: the two lines, which ProcessEntityCollision enables and moves.
    pedLines_[0] = {{0.0f, 0.0f, 0.0f}, 0.0f, {0.0f, 0.0f, -1.0f}, 0.0f};
    pedLines_[1] = {{0.0f, 0.0f, 0.0f}, 0.0f, {0.0f, 0.0f, 1.0f}, 0.0f};
}

void PedPhysicsWorld::ProcessControl(PedPhysicsState& ped, const PedPhysicsFrameInput& input) {
    ProcessControl(ped, input, {});
}

void PedPhysicsWorld::ProcessControl(PedPhysicsState& ped, const PedPhysicsFrameInput& frameInput,
                                     const PedIntelligenceHook& intelligence) {
    PedPhysicsFrameInput input = frameInput;
    timeStep = input.timeStep;
    stepRate = input.rate;
    timeInMilliseconds = input.timeInMilliseconds;
    // CPlayerPed::ProcessControl (0x60EA90) before CPed::ProcessControl: the breath comes back
    // unless HandlePlayerBreath ran since the last frame.
    if (water && IsPlayer(ped)) {
        RefillPlayerBreath(ped, timeStep, input.airInLung);
    }
    // 0x5E8E89: a ped jumping out of its vehicle (bKnockedOffBike) keeps ignoring it while it
    // stands, or drowns, still and free, until its spheres no longer touch the vehicle; with no
    // vehicle the flag goes at once. (m_pEntityIgnoredCollision, cleared too, is not kept.)
    if ((ped.pedFlags[1] & 0x80000000u) != 0 &&
        ((ped.pedFlags[0] & PedFlag::kIsStanding) != 0 || (ped.pedFlags[1] & 0x80000u) != 0) &&
        ped.standingOnEntity < 0 && (ped.pedFlags[1] & PedFlag::kHeadStuckInCollision) == 0 &&
        ped.ceilingZ == kCeilingNone) {
        const Vector3& v = ped.moveSpeed;
        if ((v.x * v.x + v.y * v.y) + v.z * v.z < 0.01f) {
            if (ped.vehicle < 0) {
                ped.pedFlags[1] &= 0x7FFFFFFFu;
            } else {
                // CCollision::ProcessColModels into the static points at 0xC092A8.
                std::array<ColPoint, 32> points{};
                const CollisionWorld::Building& car = world_.BuildingAt(ped.vehicle);
                if (ProcessColModels(ped.matrix, pedCol_, car.matrix, world_.Model(car.model), points, nullptr, nullptr,
                                     false) == 0) {
                    ped.pedFlags[1] &= 0x7FFFFFFFu;
                }
            }
        }
    }
    // 0x5E8F54: a stuck head frees itself once the ceiling is 1.5 m above the origin.
    if ((ped.pedFlags[1] & PedFlag::kHeadStuckInCollision) != 0 &&
        (ped.pedFlags[3] & PedFlag::kCheckColAboveHead) != 0 &&
        ped.matrix.position.z + 1.5f < ped.ceilingZ) {
        ped.pedFlags[1] &= ~PedFlag::kHeadStuckInCollision;
    }
    // 0x5E8F9E: per-frame flag resets.
    ped.pedFlags[0] &= 0xFFFEFFFDu;
    ped.pedFlags[1] &= 0xFFF7FFFFu;
    ped.physicalFlags &= ~PedPhysicalFlag::kSubmergedInWater;
    ped.pedFlags[2] &= 0x7FFFFFFEu;
    ped.pedFlags[3] &= 0xFFEFBEFFu;
    ped.ceilingZ = kCeilingNone;
    if ((ped.pedFlags[0] & PedFlag::kIsStanding) == 0) {
        ped.pedFlags[1] &= ~PedFlag::kHeadStuckInCollision;
    }
    // 0x5E910F: CPed::ProcessBuoyancy (PedBuoyancy.cpp); without water the exe finds none.
    if (water) {
        pedphys::Context buoyancy{*this, ped};
        pedphys::ProcessBuoyancy(buoyancy, input);
    }
    // 0x5E9152: a ped standing on a physical entity that is already in a safe position waits until
    // the moving entities have been processed (CWorld::Process runs it again).
    if ((ped.pedFlags[0] & PedFlag::kIsStanding) != 0 && !forceProcessControl && ped.standingOnEntity >= 0 &&
        (*objphys::PhysicalBody(*this, ped.standingOnEntity).entityFlags & PedEntityFlag::kIsInSafePosition) != 0) {
        ped.entityFlags |= PedEntityFlag::kWasPostponed;
        return;
    }
    // 0x5E91A4: CPedIntelligence::ProcessFirst.
    if (processFirst) {
        processFirst(ped);
    }
    // 0x5E91B4: rising peds are limited while in the air.
    const bool standing = (ped.pedFlags[0] & PedFlag::kIsStanding) != 0;
    if (!standing && ped.moveSpeed.z > 0.25f) {
        if (IsPlayer(ped)) {
            ped.moveSpeed.z = 0.25f;
        } else {
            const float factor = Pow(std::bit_cast<float>(0x3F733333u), timeStep);
            ped.moveSpeed = {ped.moveSpeed.x * factor, ped.moveSpeed.y * factor, ped.moveSpeed.z * factor};
        }
    }
    // 0x5E920D: still, standing non-players skip the physics step.
    const bool skip = !IsPlayer(ped) && standing && ped.moveSpeed.x == 0.0f && ped.moveSpeed.y == 0.0f &&
        ped.moveSpeed.z == 0.0f && (ped.moveState == 1 || ped.moveState == 0) &&
        ped.animMovingShiftLocalX == 0.0f && ped.animMovingShiftLocalY == 0.0f && ped.pedState != 0x29 &&
        (ped.pedFlags[0] & PedFlag::kIsInTheAir) == 0 && ped.standingOnEntity < 0;
    if (skip) {
        SkipPhysics(ped);
    } else {
        PhysicalProcessControl(ped, timeStep);
    }
    ped.pedFlags[2] &= 0xFFEF7FFFu;
    // CPedIntelligence::Process: the tasks, and their per-frame flags.
    if (intelligence) {
        intelligence(ped, input);
    }
    if (input.checkColAboveHead) {
        ped.pedFlags[3] |= PedFlag::kCheckColAboveHead;
    }
    if (input.fallenDown) {
        ped.pedFlags[2] |= PedFlag::kFallenDown;
    }
    if (input.testForBlockedPositions) {
        ped.pedFlags[2] |= PedFlag::kTestForBlockedPositions;
    }
    // The tail of CPed::CalculateNewVelocity (0x5E526E): world shift per frame to per step.
    if (ped.pedState != 0x37 && input.calculateNewVelocity) {
        ped.animMovingShiftX = input.rootShiftX;
        ped.animMovingShiftY = input.rootShiftY;
        if (timeStep < 0.01f && !input.slowMotion) {
            ped.animMovingShiftX = ped.animMovingShiftX * 0.01f;
            ped.animMovingShiftY = ped.animMovingShiftY * 0.01f;
        } else {
            const float inverse = 1.0f / timeStep;
            ped.animMovingShiftX = inverse * ped.animMovingShiftX;
            ped.animMovingShiftY = inverse * ped.animMovingShiftY;
        }
    }
    UpdatePosition(*this, ped, timeStep);
    ped.pedFlags[2] &= 0xFFF0FFFFu;
}

}
