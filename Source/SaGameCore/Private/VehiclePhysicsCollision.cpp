#include "VehiclePhysicsInternal.h"
#include "ObjectPhysicsInternal.h"

#include <algorithm>

// Ported from the gta_sa.exe 1.0 US disassembly (x87 at single precision, so each operation
// rounds to float in the order written). The world holds buildings; the vehicle, ped and
// object lists of the sector walks are empty here.
namespace sa::vehphys {

void ApplyMoveForce(VehiclePhysicsState& car, const Vector3& force) {
    if ((car.physicalFlags & (VehiclePhysicalFlag::kDisableMoveForce | VehiclePhysicalFlag::kInfiniteMass)) != 0) {
        return;
    }
    const float fz = (car.physicalFlags & VehiclePhysicalFlag::kDisableZ) != 0 ? 0.0f : force.z;
    const float inverse = 1.0f / car.mass;
    car.moveSpeed.x = force.x * inverse + car.moveSpeed.x;
    car.moveSpeed.y = force.y * inverse + car.moveSpeed.y;
    car.moveSpeed.z = fz * inverse + car.moveSpeed.z;
}

void ApplyTurnForce(VehiclePhysicsState& car, Vector3 force, Vector3 point) {
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableTurnForce) != 0) {
        return;
    }
    const Vector3 com = WorldCentreOfMass(car);
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableMoveForce) != 0) {
        force.z = 0.0f;
        point.z = 0.0f;
    }
    const Vector3 c = CrossProduct(Sub(point, com), force);
    const float inverse = 1.0f / car.turnMass;
    car.turnSpeed.x = inverse * c.x + car.turnSpeed.x;
    car.turnSpeed.y = inverse * c.y + car.turnSpeed.y;
    car.turnSpeed.z = inverse * c.z + car.turnSpeed.z;
}

void ApplyForce(VehiclePhysicsState& car, Vector3 force, Vector3 point, bool turn) {
    const float fz = (car.physicalFlags & VehiclePhysicalFlag::kDisableZ) != 0 ? 0.0f : force.z;
    if ((car.physicalFlags & (VehiclePhysicalFlag::kDisableMoveForce | VehiclePhysicalFlag::kInfiniteMass)) == 0) {
        const float inverse = 1.0f / car.mass;
        car.moveSpeed.x = force.x * inverse + car.moveSpeed.x;
        car.moveSpeed.y = force.y * inverse + car.moveSpeed.y;
        car.moveSpeed.z = fz * inverse + car.moveSpeed.z;
    }
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableTurnForce) != 0 || !turn) {
        return;
    }
    float turnMass = car.turnMass;
    Vector3 com{};
    if ((car.physicalFlags & VehiclePhysicalFlag::kInfiniteMass) != 0) {
        const float z = car.centreOfMass.z;
        turnMass = z * car.mass * z * 0.5f + turnMass;
    } else {
        com = Multiply3x3(car.matrix, car.centreOfMass);
    }
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableMoveForce) != 0) {
        point.z = 0.0f;
        force.z = 0.0f;
    }
    const Vector3 c = CrossProduct(Sub(point, com), force);
    const float inverse = 1.0f / turnMass;
    car.turnSpeed.x = inverse * c.x + car.turnSpeed.x;
    car.turnSpeed.y = inverse * c.y + car.turnSpeed.y;
    car.turnSpeed.z = inverse * c.z + car.turnSpeed.z;
}

void ApplyFrictionForce(VehiclePhysicsState& car, Vector3 force, Vector3 point) {
    const float fz = (car.physicalFlags & VehiclePhysicalFlag::kDisableZ) != 0 ? 0.0f : force.z;
    if ((car.physicalFlags & (VehiclePhysicalFlag::kDisableMoveForce | VehiclePhysicalFlag::kInfiniteMass)) == 0) {
        const float inverse = 1.0f / car.mass;
        car.frictionMoveSpeed.x = force.x * inverse + car.frictionMoveSpeed.x;
        car.frictionMoveSpeed.y = force.y * inverse + car.frictionMoveSpeed.y;
        car.frictionMoveSpeed.z = fz * inverse + car.frictionMoveSpeed.z;
    }
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableTurnForce) != 0) {
        return;
    }
    float turnMass = car.turnMass;
    Vector3 com{};
    if ((car.physicalFlags & VehiclePhysicalFlag::kInfiniteMass) != 0) {
        const float z = car.centreOfMass.z;
        turnMass = z * car.mass * z * 0.5f + turnMass;
    } else {
        com = Multiply3x3(car.matrix, car.centreOfMass);
    }
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableMoveForce) != 0) {
        point.z = 0.0f;
        force.z = 0.0f;
    }
    const Vector3 c = CrossProduct(Sub(point, com), force);
    const float inverse = 1.0f / turnMass;
    car.frictionTurnSpeed.x = inverse * c.x + car.frictionTurnSpeed.x;
    car.frictionTurnSpeed.y = inverse * c.y + car.frictionTurnSpeed.y;
    car.frictionTurnSpeed.z = inverse * c.z + car.frictionTurnSpeed.z;
}

Vector3 GetSpeed(const VehiclePhysicsState& car, const Vector3& point) {
    const Vector3 d = Sub(point, WorldCentreOfMass(car));
    const Vector3 turn = Add(car.turnSpeed, car.frictionTurnSpeed);
    const Vector3 c = CrossProduct(turn, d);
    return {car.moveSpeed.x + c.x + car.frictionMoveSpeed.x, c.y + car.moveSpeed.y + car.frictionMoveSpeed.y,
            c.z + car.moveSpeed.z + car.frictionMoveSpeed.z};
}

void ApplyMoveSpeed(Context& c) {
    auto& car = c.car;
    if ((car.physicalFlags & (VehiclePhysicalFlag::kDontApplySpeed | VehiclePhysicalFlag::kDisableMoveForce)) != 0) {
        car.moveSpeed = {};
        return;
    }
    const float ts = c.ts();
    auto& p = car.matrix.position;
    p.x = ts * car.moveSpeed.x + p.x;
    p.y = ts * car.moveSpeed.y + p.y;
    p.z = ts * car.moveSpeed.z + p.z;
}

void ApplyTurnSpeed(Context& c) {
    auto& car = c.car;
    if ((car.physicalFlags & VehiclePhysicalFlag::kDontApplySpeed) != 0) {
        car.turnSpeed = {};
        return;
    }
    const float ts = c.ts();
    const Vector3 turn{ts * car.turnSpeed.x, ts * car.turnSpeed.y, ts * car.turnSpeed.z};
    auto& m = car.matrix;
    m.right = Add(CrossProduct(turn, m.right), m.right);
    m.forward = Add(CrossProduct(turn, m.forward), m.forward);
    m.up = Add(CrossProduct(turn, m.up), m.up);
    if ((car.physicalFlags & (VehiclePhysicalFlag::kInfiniteMass | VehiclePhysicalFlag::kDisableMoveForce)) == 0) {
        const Vector3 offset = Multiply3x3(m, Neg(car.centreOfMass));
        m.position = Add(CrossProduct(turn, offset), m.position);
    }
}

void ApplySpeed(Context& c) {
    // 0x547B94: the disable-Z (snooker) branch is not reached by vehicles.
    ApplyMoveSpeed(c);
    ApplyTurnSpeed(c);
}

void SkipPhysics(VehiclePhysicsState& car) {
    car.entityFlags &= 0xFFFFEF97u;
    if (car.status == kStatusSimple) {
        return;
    }
    car.physicalFlags &= ~VehiclePhysicalFlag::kOnSolidSurface;
    car.numEntitiesCollided = 0;
    car.pieceType = 0;
    car.damageIntensity = 0.0f;
    car.damageEntity = -1;
    car.frictionTurnSpeed = {};
    car.frictionMoveSpeed = {};
}

namespace {

constexpr float kMinimumStep = std::bit_cast<float>(0x3727C5ACu); // 1e-5

}

// CPhysical::AddCollisionRecord (0x543490) for a building or object entity.
void AddCollisionRecord(Context& c, std::int32_t building) {
    auto& car = c.car;
    car.physicalFlags |= VehiclePhysicalFlag::kOnSolidSurface;
    car.lastCollisionTime = c.world.timeInMilliseconds;
    if ((car.physicalFlags & VehiclePhysicalFlag::kCanBeCollidedWith) == 0) {
        return;
    }
    for (std::uint32_t i = 0; i < car.numEntitiesCollided; ++i) {
        if (car.collidedEntities[i] == building) {
            return;
        }
    }
    if (car.numEntitiesCollided < car.collidedEntities.size()) {
        car.collidedEntities[car.numEntitiesCollided++] = building;
    }
}

namespace {

// CPhysical::SetDamagedPieceRecord (0x5428C0) against a building.
void SetDamagedPieceRecord(Context& c, float intensity, std::int32_t building, const ColPoint& point,
                           float distanceMult) {
    auto& car = c.car;
    if (intensity > car.damageIntensity) {
        car.damageIntensity = intensity;
        car.pieceType = point.pieceA;
        car.damageEntity = building;
        car.lastCollisionPosn = point.point;
        car.lastCollisionImpactVelocity = {distanceMult * point.normal.x, distanceMult * point.normal.y,
                                           distanceMult * point.normal.z};
    }
}

pedphys::BoundRect VehicleBoundRect(const VehiclePhysicsState& car) {
    const Vector3 centre = TransformPoint(car.matrix, car.collision.sphereCentre);
    const float r = car.collision.sphereRadius;
    return {centre.x - r, centre.y + r, centre.x + r, centre.y - r};
}

template <typename Visit>
bool ForEachSector(const pedphys::BoundRect& rect, Visit visit) {
    for (std::int32_t y = pedphys::Sector(rect.bottom); y <= pedphys::Sector(rect.top); ++y) {
        for (std::int32_t x = pedphys::Sector(rect.left); x <= pedphys::Sector(rect.right); ++x) {
            if (visit(x, y)) {
                return true;
            }
        }
    }
    return false;
}

// The building checks of ProcessCollisionSectorList (0x54BC0F) and ProcessShiftSectorList
// (0x546844): a vehicle (other than a train) keeps colliding with buildings under
// bDisableCollisionForce. Nothing is attached or ignored; DoesNotCollideWithFlyers needs
// bDontCollideWithFlyers, which cars never have.
bool BuildingCollisionDisabled(const VehiclePhysicsState& car) {
    return (car.physicalFlags & VehiclePhysicalFlag::kDisableZ) != 0 &&
        (car.physicalFlags & VehiclePhysicalFlag::kApplyGravity) == 0;
}

void SetSafe(VehiclePhysicsState& car) {
    car.entityFlags = (car.entityFlags & ~VehicleEntityFlag::kIsStuck) | VehicleEntityFlag::kIsInSafePosition;
}

float MovedDistance(const Vector3& now, const Vector3& before) {
    const Vector3 d = Sub(now, before);
    return std::sqrt(SquaredXYZ(d));
}

}  // namespace

// CPhysical::ProcessEntityCollision (0x546D00): the body's collision against the entity's,
// without suspension lines.
int PhysicalProcessEntityCollision(Context& c, std::int32_t entity, std::array<ColPoint, 32>& points) {
    auto& body = c.car;
    auto& collision = c.world.World();
    const auto& other = collision.BuildingAt(entity);
    const int count = ProcessColModels(body.matrix, body.collisionWithoutLines, other.matrix, collision.Model(other.model),
                                       points, nullptr, nullptr, false);
    if (count <= 0) {
        return count;
    }
    AddCollisionRecord(c, entity);
    const bool isBuilding = collision.KindAt(entity) != CollisionWorld::EntityKind::Object;
    bool wall = isBuilding;
    if (!isBuilding && c.world.objects) {
        objphys::Body object = objphys::ObjectBody(*c.world.objects, entity);
        objphys::AddCollisionRecord(*c.world.objects, object, kVehiclePhysicsVehicle);
        wall = object.Static();
    }
    if (wall) {
        body.entityFlags |= VehicleEntityFlag::kHasHitWall;
    }
    return count;
}

// CAutomobile::ProcessEntityCollision (0x6ACE70) against a building or an object.
int ProcessEntityCollision(Context& c, std::int32_t building, std::array<ColPoint, 32>& points) {
    if (IsBike(c.car)) {
        return BikeProcessEntityCollision(c, building, points);
    }
    auto& car = c.car;
    if (car.kind == VehicleKind::Boat) {
        return PhysicalProcessEntityCollision(c, building, points);
    }
    auto& world = c.world;
    auto& collision = world.World();
    if (car.status != kStatusSimple) {
        car.vehicleFlags |= VehicleFlag::kVehicleColProcessed;
    }
    std::array<float, 4> touch = car.wheelsSuspensionCompression;
    const std::array<float, 4> original = car.wheelsSuspensionCompression;
    // Lines are hidden while skipping line collision or shifting.
    const bool lines = (car.physicalFlags & (VehiclePhysicalFlag::kSkipLineCol | VehiclePhysicalFlag::kProcessingShift)) == 0;
    ColModel& col = lines ? car.collision : car.collisionWithoutLines;
    const auto& entity = collision.BuildingAt(building);
    ColModel& other = collision.Model(entity.model);
    const bool isBuilding = collision.KindAt(building) != CollisionWorld::EntityKind::Object;
    int count = ProcessColModels(car.matrix, col, entity.matrix, other, points, world.lineColPoints.data(),
                                 touch.data(), false);
    int wheels = 0;
    if (lines) {
        for (int i = 0; i < 4; ++i) {
            const auto w = static_cast<std::size_t>(i);
            if (!(touch[w] < 1.0f) || !(touch[w] < car.wheelsSuspensionCompression[w])) {
                continue;
            }
            car.wheelsSuspensionCompression[w] = touch[w];
            car.wheelColPoint[w] = world.lineColPoints[w];
            ++wheels;
            car.collisionLighting[w] = world.lineColPoints[w].lightingB;
            car.contactSurface = world.lineColPoints[w].surfaceB;
            if (isBuilding) {
                // A building: m_pEntityWeAreOn, and its tunnel flags (never set here).
                car.entityWeAreOn = building;
            } else {
                // 0x6AD0FE: m_apWheelCollisionEntity / m_vWheelCollisionPos, whose speed the
                // wheels subtract in ProcessControl, are not ported.
                ++world.unportedPaths;
            }
        }
    }
    if (count <= 0 && wheels <= 0) {
        return count;
    }
    AddCollisionRecord(c, building);
    bool wall = isBuilding;
    if (!isBuilding && world.objects) {
        // The object records the car too; it is a wall when nothing can push it.
        objphys::Body object = objphys::ObjectBody(*world.objects, building);
        objphys::AddCollisionRecord(*world.objects, object, kVehiclePhysicsVehicle);
        wall = object.Has(PedPhysicalFlag::kDisableCollisionForce);
    }
    if (count > 0 && wall) {
        car.entityFlags |= VehicleEntityFlag::kHasHitWall;
    }
    // 0x6AD482: the extra wheel contacts come from buildings only.
    if (wheels <= 0 || !isBuilding || !(car.handling.suspensionHighSpeedCompressionDamping > 0.0f)) {
        return count;
    }
    // 0x6AD4B4: wheels that sank fast push back as extra contacts (pieces 13..16).
    for (int i = 0; i < 4; ++i) {
        const auto w = static_cast<std::size_t>(i);
        const float rest = 1.0f - car.suspensionSpringLength[w] / car.suspensionLineLength[w];
        float limit = (1.0f - rest) * car.wheelsSuspensionCompressionPrev[w] + rest;
        if (original[w] < limit) {
            limit = original[w];
        }
        const float sank = (limit - car.wheelsSuspensionCompression[w]) * car.suspensionLineLength[w];
        if (!(sank > 0.1f)) {
            continue;
        }
        if (car.wheelStatus[w] != 0) {
            continue;
        }
        const ColPoint& wheel = car.wheelColPoint[w];
        if (world.Surfaces().GetAdhesionGroup(wheel.surfaceB) == AdhesionGroup::Sand ||
            wheel.surfaceB == kSurfaceRailTrack) {
            continue;
        }
        ColPoint& out = points[static_cast<std::size_t>(count)];
        out = wheel;
        // 0xC1C214 (subtracted here) is never written by the game: it stays 0.
        float depthSank = sank - 0.0f;
        if (0.2f < depthSank) {
            depthSank = 0.2f;
        }
        const Vector3& v = car.moveSpeed;
        const Vector3& f = car.matrix.forward;
        float forward = std::fabs(DotZYX(v, f));
        if (forward > 0.3f) {
            forward = 0.3f;
        }
        const Vector3& n = wheel.normal;
        const Vector3& up = car.matrix.up;
        const float normalUp = std::fabs(n.z * up.z + n.x * up.x + up.y * n.y);
        out.depth = normalUp * forward * depthSank * std::bit_cast<float>(0x40555555u) *
            car.handling.suspensionHighSpeedCompressionDamping;
        out.pieceA = i == 0 ? 13 : i == 1 ? 15 : i == 2 ? 14 : 16;
        out.surfaceA = kSurfaceWheelBase;
        out.surfaceB = kSurfaceWheelBase;
        if (count < 31) {
            ++count;
        }
    }
    return count;
}

namespace {

// What CAudioEngine::ReportCollision reads of the entity a vehicle hits alone: a ped, an object,
// another vehicle or a building (whose model the collision world does not keep).
AudioCollisionBody EntityAudioBody(VehiclePhysicsWorld& world, std::int32_t entity) {
    if (IsPedPhysicsPed(entity)) {
        if (PedPhysicsState* ped = world.pedWorld ? world.pedWorld->PedAt(entity) : nullptr) {
            return objphys::AudioBodyOf(objphys::PedBody(*ped));
        }
    } else if (world.objects && world.World().KindAt(entity) == CollisionWorld::EntityKind::Object) {
        return objphys::AudioBodyOf(objphys::ObjectBody(*world.objects, entity));
    } else if (VehiclePhysicsState* other = OtherVehicle(world, entity)) {
        objphys::Body b;
        b.id = other->worldEntity;
        b.car = other;
        b.m = &other->matrix;
        b.move = &other->moveSpeed;
        b.turn = &other->turnSpeed;
        b.physicalFlags = &other->physicalFlags;
        return objphys::AudioBodyOf(b);
    }
    AudioCollisionBody a;
    a.handle = (std::uint64_t{1} << 32) | static_cast<std::uint32_t>(entity);
    a.type = 1;
    a.modelId = -1;
    return a;
}

// 0x545477 / 0x544E43: CAudioEngine::ReportCollision of the response; a resting body (relVelSq 0)
// makes no sound.
void ReportAltCollisionAudio(Context& c, std::int32_t entity, const ColPoint& point, float impulse, bool resting) {
    VehiclePhysicsWorld& world = c.world;
    if (!world.reportCollisionAudio) {
        return;
    }
    VehiclePhysicsState& car = c.car;
    objphys::Body self;
    self.id = car.worldEntity;
    self.car = &car;
    self.m = &car.matrix;
    self.move = &car.moveSpeed;
    self.turn = &car.turnSpeed;
    self.physicalFlags = &car.physicalFlags;
    AudioCollisionReport r;
    r.a = objphys::AudioBodyOf(self);
    r.b = EntityAudioBody(world, entity);
    r.surfaceA = point.surfaceA;
    r.surfaceB = point.surfaceB;
    r.position = point.point;
    r.normal = point.normal;
    r.impulse = impulse;
    r.relVelSq = resting ? 0.0f : 1.0f;
    world.collisionAudio.push_back(r);
}

// CPhysical::ApplyCollisionAlt (0x544D50) for a body with turn forces. fixedEntity: the entity
// is a building or cannot be pushed (bDisableCollisionForce).
bool ApplyCollisionAlt(Context& c, const ColPoint& point, std::int32_t entity, bool fixedEntity, float& intensity,
                       Vector3& outMove, Vector3& outTurn) {
    auto& car = c.car;
    const Vector3 r = Sub(point.point, car.matrix.position);
    const Vector3 v = GetSpeed(car, r);
    // bAddMovingCollisionSpeed (moving components of forklifts and dozers) is never set here.
    const Vector3& n = point.normal;
    const float normalSpeed = n.x * v.x + v.z * n.z + n.y * v.y;
    if (!(normalSpeed < 0.0f)) {
        return false;
    }
    const Vector3 com = WorldCentreOfMass(car);
    const float massAlong = EffectiveMass(car, Sub(r, com), n);
    float limit = c.ts() * 0.008f;
    int kind = 0;
    if ((car.physicalFlags & VehiclePhysicalFlag::kSubmergedInWater) == 0 && IsBike(car) &&
        (car.status == 4 || car.status == 5)) {
        // 0x54503E: an abandoned or wrecked bike (m_nVehicleType 9) lying about.
        limit = std::bit_cast<float>(0x3FD9999Au) * limit; // 0x863B80, 1.7
        kind = 3;
    } else if ((car.physicalFlags & VehiclePhysicalFlag::kSubmergedInWater) == 0 && car.matrix.up.z < -0.3f) {
        limit = 1.4f * limit;
        kind = 2;
    }
    bool impulseSet = false;
    if ((kind == 2 || kind == 3) && std::fabs(car.moveSpeed.x) < limit && std::fabs(car.moveSpeed.y) < limit &&
        std::fabs(car.moveSpeed.z) < limit + limit) {
        // An upside-down car or a bike lying on the ground stops bouncing (0x5451A4, 0x545215:
        // both -0.95).
        intensity = std::bit_cast<float>(0xBF733333u) * massAlong * normalSpeed;
        impulseSet = true;
    }
    if (!impulseSet) {
        intensity = -((car.elasticity + 1.0f) * massAlong * normalSpeed);
    }
    const float impulse = intensity;
    Vector3 force{n.x * impulse, n.y * impulse, n.z * impulse};
    if ((car.physicalFlags & 0xE0u) != 0) {
        ApplyForce(car, force, r, true);
        ReportAltCollisionAudio(c, entity, point, intensity / massAlong, impulseSet);
        return true;
    }
    const Vector3 dv = DivideByReciprocal(force, car.mass);
    // 0x545312: a vehicle that has hit a wall takes the plain speed change when it is fast
    // (MagnitudeSqr 0x406DA0 above 0.1) or the entity is neither a building nor fixed.
    bool boost = true;
    if (car.HasHitWall() && (SquaredXYZ(car.moveSpeed) > 0.1f || !fixedEntity)) {
        boost = false;
    }
    if (boost) {
        outMove = Add(outMove, {dv.x * 1.2f, dv.y * 1.2f, dv.z * 1.2f});
    } else {
        outMove = Add(outMove, dv);
    }
    force = {force.x * 0.8f, force.y * 0.8f, force.z * 0.8f};
    const Vector3 cross = CrossProduct(Sub(r, Multiply3x3(car.matrix, car.centreOfMass)), force);
    outTurn = Add(outTurn, DivideByReciprocal(cross, car.turnMass));
    ReportAltCollisionAudio(c, entity, point, intensity / massAlong, impulseSet);
    return true;
}

// CPhysical::ApplyFriction (0x5454C0) for a body with turn forces.
bool ApplyFriction(Context& c, float friction, const ColPoint& point) {
    auto& car = c.car;
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableCollisionForce) != 0) {
        return false;
    }
    const Vector3 r = Sub(point.point, car.matrix.position);
    const Vector3 v = GetSpeed(car, r);
    const Vector3& n = point.normal;
    const float normalSpeed = v.y * n.y + v.z * n.z + v.x * n.x;
    const Vector3 t{v.x - normalSpeed * n.x, v.y - normalSpeed * n.y, v.z - normalSpeed * n.z};
    const float speed = std::sqrt(t.z * t.z + t.y * t.y + t.x * t.x);
    if (!(speed > 0.0f)) {
        return false;
    }
    const float inverse = 1.0f / speed;
    const Vector3 dir{inverse * t.x, t.y * inverse, t.z * inverse};
    const Vector3 com = Multiply3x3(car.matrix, car.centreOfMass);
    float impulse = -(EffectiveMass(car, Sub(r, com), dir) * speed);
    const float limit = -friction;
    if (impulse < limit) {
        impulse = limit;
    }
    ApplyFrictionForce(car, {dir.x * impulse, dir.y * impulse, dir.z * impulse}, r);
    // 0x5457A6: sparks above 0.1 on spark surfaces (effects only, not ported).
    return true;
}

// CPhysical::ApplySoftCollision (0x543890) for an automobile against a building.
bool ApplySoftCollision(Context& c, const ColPoint& point, float& intensity) {
    auto& car = c.car;
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableTurnForce) != 0) {
        // 0x5438AE: such a body goes through the move-only variant (0x5435C0), not ported.
        ++c.world.unportedPaths;
    }
    const Vector3 r = Sub(point.point, car.matrix.position);
    if (point.pieceA < 13 || point.pieceA > 16) {
        // 0x543C18: any other piece is pushed out along the unchanged normal, at most 0.5 deep,
        // and only while it moves into the surface.
        const Vector3 v = GetSpeed(car, r);
        const Vector3& n = point.normal;
        const float normalSpeed = v.y * n.y + v.z * n.z + v.x * n.x;
        const float massAlong = EffectiveMass(car, Sub(r, WorldCentreOfMass(car)), n);
        const float depth = 0.5f < point.depth ? 0.5f : point.depth;
        const float pushed = depth * c.ts() * 2.0f * massAlong * 0.008f;
        if (!(normalSpeed < 0.0f)) {
            intensity = 0.0f;
            return false;
        }
        intensity = pushed - massAlong * normalSpeed * 0.95f;
        if (intensity == 0.0f) {
            return false;
        }
        const float applied = intensity;
        ApplyForce(car, {n.x * applied, n.y * applied, n.z * applied}, r, true);
        if (intensity < 0.0f) {
            intensity = intensity * -1.0f;
        }
        return true;
    }
    const Vector3 v = GetSpeed(car, r);
    Vector3 n = point.normal;
    const float normalSpeed = v.y * n.y + v.z * n.z + v.x * n.x;
    const Vector3 com = WorldCentreOfMass(car);
    const float massAlong = EffectiveMass(car, Sub(r, com), n);
    const float pushed = point.depth * c.ts() * 2.0f * massAlong * 0.008f;
    intensity = pushed;
    if (normalSpeed < 0.0f) {
        intensity = pushed - 0.4f * massAlong * normalSpeed;
    }
    // 0x543B2F: most of the push along the car's right axis is dropped.
    const Vector3& right = car.matrix.right;
    const float along = (n.y * right.y + n.z * right.z + n.x * right.x) * 0.9f;
    n = {n.x - along * right.x, n.y - along * right.y, n.z - along * right.z};
    if (intensity == 0.0f) {
        return false;
    }
    const float applied = intensity;
    ApplyForce(car, {n.x * applied, n.y * applied, n.z * applied}, r, true);
    if (intensity < 0.0f) {
        intensity = intensity * -1.0f;
    }
    return true;
}

}  // namespace

// The one-body response to a building's contacts (0x54C94B..0x54CEFA).
bool OneBodyResponse(Context& c, std::int32_t building, bool stuck, bool& result, float& maxIntensity) {
    SetScanCode(c.world, building);
    const int count = ProcessEntityCollision(c, building, c.world.colPoints);
    return OneBodyPoints(c, count, building, stuck, result, maxIntensity);
}

// The response itself, to the contacts already in the world's colPoints; entity is what the
// car's damage record names.
bool OneBodyPoints(Context& c, int count, std::int32_t building, bool stuck, bool& result, float& maxIntensity) {
    auto& car = c.car;
    auto& world = c.world;
    if (count <= 0) {
        return false;
    }
    // What CPhysical::ApplyCollisionAlt reads from the entity (0x545331).
    bool fixedEntity = true;
    if (IsPedPhysicsPed(building)) {
        const PedPhysicsState* ped = world.pedWorld ? world.pedWorld->PedAt(building) : nullptr;
        fixedEntity = ped && (ped->physicalFlags & PedPhysicalFlag::kDisableCollisionForce) != 0;
    } else if (world.objects && world.World().KindAt(building) == CollisionWorld::EntityKind::Object) {
        fixedEntity = (world.objects->Object(building).physicalFlags & PedPhysicalFlag::kDisableCollisionForce) != 0;
    } else if (const VehiclePhysicsState* other = OtherVehicle(world, building)) {
        fixedEntity = (other->physicalFlags & VehiclePhysicalFlag::kDisableCollisionForce) != 0;
    }
    std::uint8_t accepted = 0;
    maxIntensity = 0.0f;
    float intensity = 0.0f;
    Vector3 outMove{}, outTurn{};
    const bool contacted = (car.entityFlags & VehicleEntityFlag::kHasContacted) != 0;
    for (int i = 0; i < count; ++i) {
        const ColPoint& point = world.colPoints[static_cast<std::size_t>(i)];
        const bool soft = stuck || (point.pieceA >= 13 && point.pieceA <= 16);
        if (soft) {
            if (!ApplySoftCollision(c, point, intensity) || contacted) {
                continue;
            }
            if (point.surfaceA == kSurfaceWheelBase && point.surfaceB == kSurfaceWheelBase) {
                continue;
            }
            const float friction = world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB);
            if (ApplyFriction(c, friction, point)) {
                car.entityFlags |= VehicleEntityFlag::kHasContacted;
            }
            continue;
        }
        if (!ApplyCollisionAlt(c, point, building, fixedEntity, intensity, outMove, outTurn)) {
            continue;
        }
        ++accepted;
        if (intensity > maxIntensity) {
            maxIntensity = intensity;
        }
        // 0x54CB12: a boat against surface 43 records no damage and takes no friction.
        const bool boatSurface = car.kind == VehicleKind::Boat && point.surfaceB == 0x2B;
        if (!boatSurface) {
            SetDamagedPieceRecord(c, intensity, building, point, 1.0f);
        }
        if (contacted) {
            continue;
        }
        float friction = world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB) / static_cast<float>(count);
        if (boatSurface) {
            friction = 0.0f;
        } else if (car.kind == VehicleKind::Boat) {
            // 0x54CB5B (m_nVehicleType 5): a boat takes no friction from walls and steep
            // ground (normal z <= 0.6), three times as much on loose ground and sand.
            if (!(point.normal.z > 0.6f)) {
                friction = 0.0f;
            } else {
                const auto group = static_cast<int>(world.Surfaces().GetAdhesionGroup(point.surfaceB));
                if (group == 3 || group == 4) {
                    friction = friction * 3.0f;
                }
            }
        } else if (car.modelId == 0x1B9) {
            friction = friction * 0.2f;  // 0x54CB44: MI_RCBANDIT
        } else if (car.status == 5) {
            friction = friction * 3.0f;  // 0x54CBC5: a wreck (STATUS_WRECKED) rubs three times as much
        // 0x54CBD9: an upright car (up.z > 0.3) nearly at rest takes no friction from its body.
        } else if (car.matrix.up.z > 0.3f && SquaredXYZ(car.moveSpeed) < 0.02f && SquaredXYZ(car.turnSpeed) < 0.01f) {
            friction = 0.0f;
        } else if (car.status == 4 || DotZYX(point.normal, car.matrix.up) < 0.707f) {
            friction = 150.0f / car.mass * friction * intensity;
        }
        if (ApplyFriction(c, friction, point)) {
            car.entityFlags |= VehicleEntityFlag::kHasContacted;
        }
    }
    if (accepted == 0) {
        return false;
    }
    const float inverse = 1.0f / static_cast<float>(accepted);
    car.moveSpeed.x = outMove.x * inverse + car.moveSpeed.x;
    car.moveSpeed.y = outMove.y * inverse + car.moveSpeed.y;
    car.moveSpeed.z = outMove.z * inverse + car.moveSpeed.z;
    car.turnSpeed.x = outTurn.x * inverse + car.turnSpeed.x;
    car.turnSpeed.y = outTurn.y * inverse + car.turnSpeed.y;
    car.turnSpeed.z = outTurn.z * inverse + car.turnSpeed.z;
    if (!world.noMoreCollisionTorque && car.status == kStatusPlayer && std::fabs(car.moveSpeed.x) > 0.2f &&
        std::fabs(car.moveSpeed.y) > 0.2f && (car.physicalFlags & VehiclePhysicalFlag::kSubmergedInWater) == 0) {
        // 0x54CE1D: a fast player car takes back part of the push as friction.
        const float points = static_cast<float>(count);
        car.frictionMoveSpeed.x = car.frictionMoveSpeed.x - outMove.x * 0.3f / points;
        car.frictionMoveSpeed.y = car.frictionMoveSpeed.y - outMove.y * 0.3f / points;
        const Vector3 scaled{outTurn.x * -0.3f, outTurn.y * -0.3f, outTurn.z * -0.3f};
        car.frictionTurnSpeed = Add(DivideByReciprocal(scaled, points), car.frictionTurnSpeed);
    }
    if (!world.secondShift) {
        return true;
    }
    result = true;
    return false;
}

namespace {

// CPhysical::ProcessCollisionSectorList (0x54BA60): buildings, then objects.
bool ProcessCollisionSectorList(Context& c, std::int32_t sectorX, std::int32_t sectorY) {
    auto& car = c.car;
    auto& world = c.world;
    auto& collision = world.World();
    const float radius = car.collision.sphereRadius;
    const Vector3 centre = TransformPoint(car.matrix, car.collision.sphereCentre);
    bool result = false;
    c.thisIntensity = -1.0f;   // 0x54BACA
    c.entityIntensity = -1.0f;
    const auto& list = collision.SectorBuildings(sectorX, sectorY);
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const std::int32_t building = *it;
        if (!collision.BuildingAt(building).usesCollision || ScanCodeCurrent(world, building)) {
            continue;
        }
        if (!pedphys::BuildingIsTouching(collision, building, centre, radius)) {
            continue;
        }
        car.physicalFlags &= ~VehiclePhysicalFlag::kSkipLineCol;
        const bool stuck = (car.physicalFlags & VehiclePhysicalFlag::kInfiniteMass) != 0 &&
            (car.entityFlags & VehicleEntityFlag::kIsStuck) != 0;
        const bool disabled = BuildingCollisionDisabled(car);
        if ((car.entityFlags & VehicleEntityFlag::kUsesCollision) == 0 || disabled) {
            SetScanCode(world, building);
            if (!disabled) {
                const int count = ProcessEntityCollision(c, building, world.colPoints);
                if ((car.physicalFlags & VehiclePhysicalFlag::kForceHitReturnFalse) != 0 && count > 0) {
                    return true;
                }
            }
            continue;
        }
        float maxIntensity = 0.0f;
        if (OneBodyResponse(c, building, stuck, result, maxIntensity)) {
            return true;
        }
    }
    // The vehicles of the repeat sector (+0), then the objects (+8).
    if (world.vehicleAt && (world.objects || world.pedWorld)) {
        const std::vector<std::int32_t> vehicles = collision.RepeatSectorVehicles(sectorX, sectorY);
        for (auto it = vehicles.rbegin(); it != vehicles.rend(); ++it) {
            if (VisitVehicle(c, *it, centre, radius, result) == 1) {
                return true;
            }
        }
    }
    if (world.objects) {
        const std::vector<std::int32_t> objects = collision.RepeatSectorObjects(sectorX, sectorY);
        for (auto it = objects.rbegin(); it != objects.rend(); ++it) {
            if (VisitObject(c, *it, centre, radius, result) == 1) {
                return true;
            }
        }
    }
    // The peds (+4) come last (the jump table 0x54CFE0).
    if (world.pedWorld) {
        const std::vector<std::int32_t> peds = world.pedWorld->RepeatSectorPeds(sectorX, sectorY);
        for (auto it = peds.rbegin(); it != peds.rend(); ++it) {
            if (VisitPed(c, *world.pedWorld->PedAt(*it), centre, radius, result) == 1) {
                return true;
            }
        }
    }
    return result;
}

bool ProcessShiftSectorList(Context& c, std::int32_t sectorX, std::int32_t sectorY) {
    auto& car = c.car;
    auto& world = c.world;
    auto& collision = world.World();
    const float radius = car.collision.sphereRadius;
    const Vector3 centre = TransformPoint(car.matrix, car.collision.sphereCentre);
    float maxDepth = 0.0f;
    Vector3 shift{};
    std::uint32_t accepted = 0;
    // The lists in the order of the jump table 0x546CF0: objects, peds, vehicles, buildings.
    if (world.objects) {
        const std::vector<std::int32_t> objects = collision.RepeatSectorObjects(sectorX, sectorY);
        for (auto it = objects.rbegin(); it != objects.rend(); ++it) {
            ShiftObject(c, *it, centre, radius, shift, maxDepth, accepted);
        }
    }
    if (world.pedWorld) {
        const std::vector<std::int32_t> peds = world.pedWorld->RepeatSectorPeds(sectorX, sectorY);
        for (auto it = peds.rbegin(); it != peds.rend(); ++it) {
            ShiftPed(c, *world.pedWorld->PedAt(*it), centre, radius, shift, maxDepth, accepted);
        }
    }
    if (world.vehicleAt && (world.objects || world.pedWorld)) {
        const std::vector<std::int32_t> vehicles = collision.RepeatSectorVehicles(sectorX, sectorY);
        for (auto it = vehicles.rbegin(); it != vehicles.rend(); ++it) {
            ShiftVehicle(c, *it, centre, radius, shift, maxDepth, accepted);
        }
    }
    const auto& list = collision.SectorBuildings(sectorX, sectorY);
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const std::int32_t building = *it;
        if (ScanCodeCurrent(world, building) || !collision.BuildingAt(building).usesCollision) {
            continue;
        }
        if (!pedphys::BuildingIsTouching(collision, building, centre, radius)) {
            continue;
        }
        if (BuildingCollisionDisabled(car)) {
            continue;
        }
        SetScanCode(world, building);
        const int count = ProcessEntityCollision(c, building, world.shiftColPoints);
        for (int i = 0; i < count; ++i) {
            const ColPoint& point = world.shiftColPoints[static_cast<std::size_t>(i)];
            if (!(point.depth > 0.0f) || (point.pieceB >= 13 && point.pieceB <= 16)) {
                continue;
            }
            ++accepted;
            shift = {shift.x + point.normal.x, shift.y + point.normal.y, shift.z + point.normal.z};
            if (point.depth > maxDepth) {
                maxDepth = point.depth;
            }
        }
    }
    if (accepted == 0) {
        return false;
    }
    const float length = std::sqrt(shift.x * shift.x + shift.z * shift.z + shift.y * shift.y);
    if (length > 1.0f) {
        const float inverse = 1.0f / length;
        shift = {shift.x * inverse, shift.y * inverse, shift.z * inverse};
    }
    Vector3 delta;
    if (shift.z < -0.5f) {
        delta = {shift.x * maxDepth * 0.75f, shift.y * maxDepth * 0.75f, shift.z * maxDepth * 0.75f};
    } else {
        // 0x546B76: a vehicle moves by 1.5 times the depth without a clamp.
        delta = {shift.x * maxDepth * 1.5f, shift.y * maxDepth * 1.5f, shift.z * maxDepth * 1.5f};
    }
    auto& p = car.matrix.position;
    p = {delta.x + p.x, delta.y + p.y, delta.z + p.z};
    // 0x546C28: a vehicle also gains speed along the (unit-clamped) push, never downwards.
    const float ts = c.ts();
    const float pushX = shift.x * 0.008f * ts;
    const float pushY = shift.y * 0.008f * ts;
    const float pushZ = (shift.z < 0.0f ? 0.0f : shift.z) * 0.008f * ts;
    car.moveSpeed = {pushX + car.moveSpeed.x, pushY + car.moveSpeed.y, pushZ + car.moveSpeed.z};
    return true;
}

// CVehicle::SpecialEntityCalcCollisionSteps (0x6D0E90).
std::uint8_t CalcCollisionSteps(VehiclePhysicsState& car, float ts, bool& beforeTimeStep, bool& unknown) {
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableCollisionForce) != 0) {
        return 1;
    }
    const float squared = SquaredXYZ(car.moveSpeed) * ts * ts;
    if (squared < 0.16f) {
        return 1;
    }
    float moved = std::sqrt(squared);
    if (car.status == kStatusPlayer) {
        // A bike (m_nVehicleType BIKE, CBmx too) takes more steps (0x6D0EF9).
        moved = moved * (IsBike(car) ? std::bit_cast<float>(0x40D55555u) : 5.0f);
    } else if (squared > 0.32f) {
        moved = moved * std::bit_cast<float>(0x40555555u);
    } else {
        moved = moved * 2.5f;
    }
    const auto steps = static_cast<std::uint8_t>(static_cast<std::int32_t>(std::ceil(static_cast<double>(moved))));
    const ColModel& col = car.collision;
    const Matrix& m = car.matrix;
    const Vector3& v = car.moveSpeed;
    float longest = std::fabs(DotZYX(v, m.forward)) * ts / (col.boxMax.y - col.boxMin.y);
    const float width = col.boxMax.x - col.boxMin.x;
    const float across = std::fabs(DotZYX(v, m.right)) * ts / width;
    if (!(longest > across)) {
        longest = across;
    }
    const float height = col.boxMax.z - col.boxMin.z;
    const float vertical = std::fabs(v.z * m.up.z + v.y * m.up.y + m.up.x * v.x) * ts / height;
    if (!(longest > vertical)) {
        longest = vertical;
    }
    if (IsBike(car)) {
        longest = longest * 1.5f;
    }
    if (longest < 1.0f) {
        beforeTimeStep = true;
    } else if (longest < 2.0f) {
        unknown = true;
    }
    return steps;
}

}

bool CheckCollision(Context& c) {
    c.car.entityFlags &= ~VehicleEntityFlag::kCollisionProcessed;
    AdvanceScanCode(c.world);
    return ForEachSector(VehicleBoundRect(c.car),
                         [&](std::int32_t x, std::int32_t y) { return ProcessCollisionSectorList(c, x, y); });
}

void ProcessControlCollisionCheck(Context& c, bool applySpeed) {
    auto& car = c.car;
    const Matrix original = car.matrix;
    car.entityFlags &= ~VehicleEntityFlag::kIsStuck;
    SkipPhysics(car);
    car.physicalFlags &= ~(VehiclePhysicalFlag::kSkipLineCol | VehiclePhysicalFlag::kProcessingShift);
    car.movingSpeed = 0.0f;
    car.wheelsSuspensionCompression = {1.0f, 1.0f, 1.0f, 1.0f};
    if (applySpeed) {
        ApplyMoveSpeed(c);
        ApplyTurnSpeed(c);
        for (std::uint16_t tries = 0; CheckCollision(c) && tries < 5; ++tries) {
            car.matrix = original;
            ApplyMoveSpeed(c);
            ApplyTurnSpeed(c);
        }
    } else {
        const std::uint32_t uses = car.entityFlags & VehicleEntityFlag::kUsesCollision;
        car.entityFlags &= ~VehicleEntityFlag::kUsesCollision;
        CheckCollision(c);
        car.entityFlags = (car.entityFlags & ~VehicleEntityFlag::kUsesCollision) | uses;
    }
    SetSafe(car);
}

}

namespace sa {

using namespace vehphys;

void VehiclePhysicsWorld::ProcessCollision(VehiclePhysicsState& car) {
    Context c{*this, car};
    car.movingSpeed = 0.0f;
    car.physicalFlags &= 0xFFFF6FFFu;
    if ((car.entityFlags & VehicleEntityFlag::kUsesCollision) == 0 ||
        (car.physicalFlags & VehiclePhysicalFlag::kDisableSimpleCollision) != 0) {
        SetSafe(car);
        return;
    }
    const Vector3 oldMove = car.moveSpeed;
    const float oldTimeStep = timeStep;
    const float oldElasticity = car.elasticity;
    Matrix oldMatrix = car.matrix;
    bool beforeTimeStep = false, unknown = false;
    const std::uint8_t steps = CalcCollisionSteps(car, timeStep, beforeTimeStep, unknown);
    const float step = oldTimeStep / static_cast<float>(steps);
    const auto finish = [&] {
        SetSafe(car);
        car.physicalFlags &= ~(VehiclePhysicalFlag::kProcessCollisionEvenIfStationary | VehiclePhysicalFlag::kSkipLineCol);
        car.elasticity = oldElasticity;
        car.movingSpeed = MovedDistance(car.matrix.position, oldMatrix.position);
    };
    if (beforeTimeStep) {
        ApplySpeed(c);
        Reorthogonalise(car.matrix);
        const std::uint32_t uses = car.entityFlags & VehicleEntityFlag::kUsesCollision;
        car.physicalFlags = (car.physicalFlags & 0xFFFF6FFFu) | VehiclePhysicalFlag::kForceHitReturnFalse;
        car.entityFlags &= ~VehicleEntityFlag::kUsesCollision;
        if (!CheckCollision(c)) {
            car.entityFlags = (car.entityFlags & ~VehicleEntityFlag::kUsesCollision) | uses;
            car.physicalFlags &= ~VehiclePhysicalFlag::kForceHitReturnFalse;
            car.vehicleFlags |= VehicleFlag::kVehicleColProcessed;
            finish();
            return;
        }
        car.entityFlags = (car.entityFlags & ~VehicleEntityFlag::kUsesCollision) | uses;
        car.physicalFlags &= ~VehiclePhysicalFlag::kForceHitReturnFalse;
        car.matrix = oldMatrix;
        car.moveSpeed = oldMove;
        // bIsLawEnforcer doubles the elasticity (0x54E495); the player's car is no police car here.
    }
    for (std::uint16_t i = 1; i < steps; ++i) {
        float t = static_cast<float>(i) * step;
        if (!(t > kMinimumStep)) {
            t = kMinimumStep;
        }
        timeStep = t;
        ApplySpeed(c);
        const bool hit = CheckCollision(c);
        car.matrix = oldMatrix;
        timeStep = oldTimeStep > kMinimumStep ? oldTimeStep : kMinimumStep;
        if (hit) {
            car.elasticity = oldElasticity;
            return;
        }
        car.wheelsSuspensionCompression = {1.0f, 1.0f, 1.0f, 1.0f};
    }
    ApplySpeed(c);
    Reorthogonalise(car.matrix);
    car.physicalFlags &= 0xFFFF6FFFu;
    const bool moving = car.moveSpeed.x != 0.0f || car.moveSpeed.y != 0.0f || car.moveSpeed.z != 0.0f ||
        car.turnSpeed.x != 0.0f || car.turnSpeed.y != 0.0f || car.turnSpeed.z != 0.0f;
    if (moving || (car.physicalFlags & VehiclePhysicalFlag::kProcessCollisionEvenIfStationary) != 0 ||
        car.status == kStatusPlayer) {
        car.vehicleFlags |= VehicleFlag::kVehicleColProcessed;
        if (CheckCollision(c)) {
            car.matrix = oldMatrix;
            car.elasticity = oldElasticity;
            return;
        }
    }
    finish();
}

void VehiclePhysicsWorld::ProcessShift(VehiclePhysicsState& car) {
    Context c{*this, car};
    const pedphys::BoundRect rect = VehicleBoundRect(car);
    car.movingSpeed = 0.0f;
    if (car.status == kStatusSimple || (car.physicalFlags & 0xE0u) != 0) {
        if ((car.physicalFlags & 0xE0u) != 0) {
            car.turnSpeed = {};
        }
        SetSafe(car);
        return;
    }
    if (car.HasHitWall() && secondShift) {
        // CVector::operator*= (0x40FEF0) by pow(0.707, ts) stored as a float (0x8CD788).
        const float damp = pedphys::Pow(std::bit_cast<float>(0x3F34FDF4u), timeStep);
        car.moveSpeed = {car.moveSpeed.x * damp, car.moveSpeed.y * damp, car.moveSpeed.z * damp};
        const float dampTurn = pedphys::Pow(std::bit_cast<float>(0x3F34FDF4u), timeStep);
        car.turnSpeed = {car.turnSpeed.x * dampTurn, car.turnSpeed.y * dampTurn, car.turnSpeed.z * dampTurn};
    }
    const Matrix oldMatrix = car.matrix;
    ApplySpeed(c);
    Reorthogonalise(car.matrix);
    AdvanceScanCode(*this);
    car.physicalFlags |= VehiclePhysicalFlag::kProcessingShift;
    bool shifted = false;
    for (std::int32_t y = pedphys::Sector(rect.bottom); y <= pedphys::Sector(rect.top); ++y) {
        for (std::int32_t x = pedphys::Sector(rect.left); x <= pedphys::Sector(rect.right); ++x) {
            if (ProcessShiftSectorList(c, x, y)) {
                shifted = true;
            }
        }
    }
    car.physicalFlags &= ~VehiclePhysicalFlag::kProcessingShift;
    (void)shifted;
    // A vehicle always checks again (0x54DCD4).
    AdvanceScanCode(*this);
    bool hit = false;
    for (std::int32_t y = pedphys::Sector(rect.bottom); y <= pedphys::Sector(rect.top); ++y) {
        for (std::int32_t x = pedphys::Sector(rect.left); x <= pedphys::Sector(rect.right); ++x) {
            if (ProcessCollisionSectorList(c, x, y)) {
                if (!secondShift) {
                    car.matrix = oldMatrix;
                    return;
                }
                hit = true;
            }
        }
    }
    if (hit) {
        car.matrix = oldMatrix;
        return;
    }
    SetSafe(car);
    car.movingSpeed = MovedDistance(car.matrix.position, oldMatrix.position);
}

}
