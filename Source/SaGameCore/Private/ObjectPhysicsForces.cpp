#include "ObjectPhysicsInternal.h"
#include "VehiclePhysics.h"

#include <algorithm>
#include <bit>
#include <cmath>

// The CPhysical force and speed helpers for any body, from the gta_sa.exe 1.0 US disassembly.
namespace sa::objphys {

void (*gTrace)(const char*, std::int32_t, const Vector3&, const Vector3&, std::uint32_t) = nullptr;

namespace {

using pedphys::CrossProduct;

constexpr float kPi = std::bit_cast<float>(0x40490FDBu);      // 0x858CB8
constexpr float kTwoPi = std::bit_cast<float>(0x40C90FDBu);   // 0x858CBC
constexpr float kDoorSwing = std::bit_cast<float>(0x3FF1463Bu); // 0x8CD7E8, 108 degrees
constexpr float kMinStep = std::bit_cast<float>(0x3727C5ACu);  // 1e-5
constexpr std::uint32_t kObjectDamaged = 0x80000;
constexpr std::uint8_t kSurfaceDamages = 0x41;

// CTimer::UpdateTimeStep (0x541F40).
void UpdateTimeStep(PedPhysicsWorld& world, float step) {
    world.timeStep = step > kMinStep ? step : kMinStep;
}

template <typename T>
void Record(T& s, std::uint32_t time, std::int32_t with) {
    s.physicalFlags |= PedPhysicalFlag::kOnSolidSurface;
    s.lastCollisionTime = time;
    if ((s.physicalFlags & PedPhysicalFlag::kCanBeCollidedWith) == 0) {
        return;
    }
    for (std::uint32_t i = 0; i < s.numEntitiesCollided; ++i) {
        if (s.collidedEntities[i] == with) {
            return;
        }
    }
    if (s.numEntitiesCollided < 6) {
        s.collidedEntities[s.numEntitiesCollided++] = with;
    }
}

template <typename T>
bool DamageRecord(T& s, float intensity, std::int32_t with, const ColPoint& point, float mult) {
    if (!(intensity > s.damageIntensity)) {
        return false;
    }
    s.damageIntensity = intensity;
    s.pieceType = point.pieceA;
    s.damageEntity = with;
    s.lastCollisionPosn = point.point;
    s.lastCollisionImpactVelocity = {mult * point.normal.x, mult * point.normal.y, mult * point.normal.z};
    return true;
}

// The matrix operations of ApplyTurnSpeed with the turn already scaled by the time step.
void Add(Vector3& to, const Vector3& v) {
    to = {v.x + to.x, v.y + to.y, v.z + to.z};
}

}

Body PedBody(PedPhysicsState& ped) {
    Body b;
    b.id = ped.worldId;
    b.ped = &ped;
    b.m = &ped.matrix;
    b.move = &ped.moveSpeed;
    b.turn = &ped.turnSpeed;
    b.frictionMove = &ped.frictionMoveSpeed;
    b.frictionTurn = &ped.frictionTurnSpeed;
    b.mass = &ped.mass;
    b.turnMass = &ped.turnMass;
    b.elasticity = &ped.elasticity;
    b.entityFlags = &ped.entityFlags;
    b.physicalFlags = &ped.physicalFlags;
    return b;
}

Body ObjectBody(PedPhysicsWorld& world, std::int32_t entity) {
    PedPhysicsObject& o = world.Object(entity);
    Body b;
    b.id = entity;
    b.object = &o;
    b.m = &world.World().MutableMatrix(entity);
    b.move = &o.moveSpeed;
    b.turn = &o.turnSpeed;
    b.frictionMove = &o.frictionMoveSpeed;
    b.frictionTurn = &o.frictionTurnSpeed;
    b.mass = &o.mass;
    b.turnMass = &o.turnMass;
    b.elasticity = &o.elasticity;
    b.entityFlags = &o.entityFlags;
    b.physicalFlags = &o.physicalFlags;
    b.centreOfMass = o.centreOfMass;
    return b;
}

Body VehicleBody(PedPhysicsWorld& world, std::int32_t entity) {
    PedPhysicsVehicle& v = world.Vehicle(entity);
    Body b;
    b.id = entity;
    b.vehicle = &v;
    b.m = &world.World().MutableMatrix(entity);
    b.move = &v.moveSpeed;
    b.turn = &v.turnSpeed;
    b.frictionMove = &v.frictionMoveSpeed;
    b.frictionTurn = &v.frictionTurnSpeed;
    b.mass = &v.mass;
    b.turnMass = &v.turnMass;
    b.elasticity = &v.elasticity;
    b.entityFlags = &v.entityFlags;
    b.physicalFlags = &v.physicalFlags;
    b.centreOfMass = v.centreOfMass;
    return b;
}

AudioCollisionBody AudioBodyOf(const Body& b) {
    AudioCollisionBody a;
    std::uint64_t type = 4;
    std::int32_t model = -1;
    if (b.ped) {
        type = 3; // a ped's model is not kept here; no ped model is one the sound choice names
    } else if (b.car) {
        type = 2;
        model = b.car->modelId;
        a.bmx = b.car->kind == VehicleKind::Bmx;
    } else if (b.vehicle) {
        type = 2;
        model = b.vehicle->modelId;
        a.bmx = b.vehicle->vehicleSubType == PedVehicleType::kBmx;
    } else if (b.object) {
        model = b.object->modelId;
    }
    std::int32_t id = b.id;
    if (!b.car && !b.vehicle && b.carIdentity) {
        // The same identity as the car's own reports (VehiclePhysicsCollision.cpp).
        type = 2;
        model = b.carIdentity->modelId;
        a.bmx = b.carIdentity->kind == VehicleKind::Bmx;
        id = b.carIdentity->worldEntity;
    }
    a.handle = (type << 32) | static_cast<std::uint32_t>(id);
    a.type = static_cast<std::uint8_t>(type);
    a.modelId = static_cast<std::int16_t>(model);
    a.physicalFlag80 = (*b.physicalFlags & 0x80u) != 0;
    a.up = b.m->up;
    a.moveSpeed = *b.move;
    a.turnSpeed = *b.turn;
    return a;
}

void ReportCollisionAudio(PedPhysicsWorld& world, const Body& a, const Body& b, std::uint8_t surfaceA,
                          std::uint8_t surfaceB, const ColPoint& point, float impulse) {
    if (!world.reportCollisionAudio) {
        return;
    }
    AudioCollisionReport r;
    r.a = AudioBodyOf(a);
    r.b = AudioBodyOf(b);
    r.surfaceA = surfaceA;
    r.surfaceB = surfaceB;
    r.position = point.point;
    r.normal = point.normal;
    r.impulse = impulse;
    world.collisionAudio.push_back(r);
}

Body PhysicalBody(PedPhysicsWorld& world, std::int32_t entity) {
    if (IsPedPhysicsPed(entity)) {
        return PedBody(*world.PedAt(entity));
    }
    return world.World().KindAt(entity) == CollisionWorld::EntityKind::Vehicle ? VehicleBody(world, entity)
                                                                              : ObjectBody(world, entity);
}

Vector3 CentreOfMassWorld(const Body& b) {
    return Multiply3x3(*b.m, b.centreOfMass);
}

void ApplyMoveForce(Body& b, Vector3 force) {
    if (b.Has(PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) {
        return;
    }
    if (b.Has(PedPhysicalFlag::kDisableZ)) {
        force.z = 0.0f;
    }
    const float inverse = 1.0f / *b.mass;
    Vector3& v = *b.move;
    v = {force.x * inverse + v.x, force.y * inverse + v.y, force.z * inverse + v.z};
}

void ApplyFrictionMoveForce(Body& b, Vector3 force) {
    if (b.Has(PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) {
        return;
    }
    if (b.Has(PedPhysicalFlag::kDisableZ)) {
        force.z = 0.0f;
    }
    const float inverse = 1.0f / *b.mass;
    Vector3& v = *b.frictionMove;
    v = {force.x * inverse + v.x, force.y * inverse + v.y, force.z * inverse + v.z};
}

namespace {

// cross(point - centre of mass, force) / turn mass, shared by ApplyTurnForce, ApplyForce and
// ApplyFrictionForce; ApplyForce and ApplyFrictionForce add the hanging object's term.
Vector3 TurnChange(const Body& b, Vector3 force, Vector3 point, bool hangingTerm) {
    float turnMass = *b.turnMass;
    Vector3 com{};
    if (b.Has(PedPhysicalFlag::kInfiniteMass)) {
        if (hangingTerm) {
            const float z = b.centreOfMass.z;
            turnMass = z * *b.mass * z * 0.5f + turnMass;
        }
    } else {
        com = CentreOfMassWorld(b);
    }
    if (b.Has(PedPhysicalFlag::kDisableMoveForce)) {
        point.z = 0.0f;
        force.z = 0.0f;
    }
    const Vector3 distance{point.x - com.x, point.y - com.y, point.z - com.z};
    const Vector3 cross = CrossProduct(distance, force);
    const float inverse = 1.0f / turnMass;
    return {inverse * cross.x, inverse * cross.y, inverse * cross.z};
}

}

void ApplyTurnForce(Body& b, Vector3 force, Vector3 point) {
    if (b.Has(PedPhysicalFlag::kDisableTurnForce)) {
        return;
    }
    const Vector3 t = TurnChange(b, force, point, false);
    Add(*b.turn, t);
}

void ApplyForce(Body& b, Vector3 force, Vector3 point, bool updateTurn) {
    Vector3 move = force;
    if (b.Has(PedPhysicalFlag::kDisableZ)) {
        move.z = 0.0f;
    }
    if (!b.Has(PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) {
        const float inverse = 1.0f / *b.mass;
        Vector3& v = *b.move;
        v = {move.x * inverse + v.x, move.y * inverse + v.y, inverse * move.z + v.z};
    }
    if (!b.Has(PedPhysicalFlag::kDisableTurnForce) && updateTurn) {
        Add(*b.turn, TurnChange(b, force, point, true));
    }
}

void ApplyFrictionForce(Body& b, Vector3 force, Vector3 point) {
    Vector3 move = force;
    if (b.Has(PedPhysicalFlag::kDisableZ)) {
        move.z = 0.0f;  // the Hoodlum stub at 0x4012FA
    }
    if (!b.Has(PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) {
        const float inverse = 1.0f / *b.mass;
        Vector3& v = *b.frictionMove;
        v = {move.x * inverse + v.x, move.y * inverse + v.y, inverse * move.z + v.z};
    }
    if (!b.Has(PedPhysicalFlag::kDisableTurnForce)) {
        Add(*b.frictionTurn, TurnChange(b, force, point, true));
    }
}

Vector3 GetSpeed(const Body& b, const Vector3& offset) {
    Vector3 com{};
    if (!b.Has(PedPhysicalFlag::kInfiniteMass)) {
        com = CentreOfMassWorld(b);
    }
    const Vector3 d{offset.x - com.x, offset.y - com.y, offset.z - com.z};
    const Vector3& t = *b.turn;
    const Vector3& ft = *b.frictionTurn;
    const Vector3 turn{t.x + ft.x, t.y + ft.y, t.z + ft.z};
    const Vector3 cross = CrossProduct(turn, d);
    const Vector3& v = *b.move;
    const Vector3& fv = *b.frictionMove;
    return {v.x + cross.x + fv.x, cross.y + v.y + fv.y, cross.z + v.z + fv.z};
}

namespace {

void ObjectApplyMoveSpeed(PedPhysicsWorld& world, Body& b) {
    if (b.Has(PedPhysicalFlag::kDontApplySpeed | PedPhysicalFlag::kDisableMoveForce)) {
        *b.move = {};
        return;
    }
    const float ts = world.timeStep;
    Vector3& p = b.m->position;
    const Vector3& v = *b.move;
    p.x = ts * v.x + p.x;
    p.y = ts * v.y + p.y;
    p.z = ts * v.z + p.z;
}

void ObjectApplyTurnSpeed(PedPhysicsWorld& world, Body& b) {
    if (b.Has(PedPhysicalFlag::kDontApplySpeed)) {
        *b.turn = {};
        return;
    }
    const float ts = world.timeStep;
    const Vector3 turn{ts * b.turn->x, ts * b.turn->y, ts * b.turn->z};
    Matrix& m = *b.m;
    Add(m.right, CrossProduct(turn, m.right));
    Add(m.forward, CrossProduct(turn, m.forward));
    Add(m.up, CrossProduct(turn, m.up));
    if (!b.Has(PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) {
        const Vector3 offset = Multiply3x3(m, {-b.centreOfMass.x, -b.centreOfMass.y, -b.centreOfMass.z});
        Add(m.position, CrossProduct(turn, offset));
    }
}

// The heading fpatan leaves on the x87 stack (CPlaceable::GetHeading, 0x441DB0). Unicorn and
// the CRT both give it from a binary64 atan2; the exe keeps 64 mantissa bits.
double Heading(const Matrix& m) {
    return std::atan2(-static_cast<double>(m.forward.x), static_cast<double>(m.forward.y));
}

}

void ObjectApplySpeed(PedPhysicsWorld& world, std::int32_t entity) {
    Body b = ObjectBody(world, entity);
    PedPhysicsObject& o = *b.object;
    const float old = world.timeStep;
    if (b.Has(PedPhysicalFlag::kDisableZ)) {
        // 0x547B9A: the snooker table walls (CWorld::SnookerTableMin/Max, set by the pool
        // script) are not ported; a pool ball moves freely.
        ++world.unportedResponses;
    }
    if (!b.Has(PedPhysicalFlag::kDisableMoveForce) || b.Has(PedPhysicalFlag::kDisableZ) ||
        !(o.doorStartAngle > -1000.0f)) {
        ObjectApplyMoveSpeed(world, b);
        ObjectApplyTurnSpeed(world, b);
        UpdateTimeStep(world, old);
        return;
    }
    // 0x5480E2: a door turns up to 108 degrees either way from its start angle and bounces
    // back from the end stop at a fifth of its speed.
    const float start = o.doorStartAngle;
    float heading = static_cast<float>(Heading(*b.m));
    if (!(start + kPi >= heading)) {
        heading = heading - kTwoPi;
    } else if (!(start - kPi <= heading)) {
        heading = heading + kTwoPi;
    }
    float newStep = -1000.0f;
    const float turnZ = b.turn->z;
    if (turnZ > 0.0f) {
        const float limit = kDoorSwing + start;
        const float reach = world.timeStep * turnZ + heading;
        if (reach > limit) {
            newStep = (limit - heading) / turnZ;
        }
    } else if (turnZ < 0.0f) {
        const float limit = start - kDoorSwing;
        const float reach = world.timeStep * turnZ + heading;
        if (reach < limit) {
            newStep = (limit - heading) / turnZ;
        }
    }
    if (!(-world.timeStep > newStep)) {
        UpdateTimeStep(world, newStep);
        ObjectApplyTurnSpeed(world, b);
        b.turn->z = -0.2f * b.turn->z;
        UpdateTimeStep(world, old - newStep);
        o.physicalFlags |= PedPhysicalFlag::kDoorHitEndStop;
    }
    ObjectApplyMoveSpeed(world, b);
    ObjectApplyTurnSpeed(world, b);
    UpdateTimeStep(world, old);
    if ((o.objectFlags & PedObjectFlag::kIsDoorMoving) != 0) {
        // 0x54826E: a moving (lockable) door stops when it swings through its start angle.
        double now = Heading(*b.m);
        if (!(X(kPi + now) >= start)) {
            now = X(now + kTwoPi);
        } else if (!(X(now - kPi) <= start)) {
            now = X(now - kTwoPi);
        }
        heading = heading - start;
        now = X(now - start);
        if (std::fabs(heading) < 0.001f) {
            heading = 0.0f;
        }
        if (std::fabs(now) < 0.001f) {
            now = 0.0;
        }
        if (X(heading * now) < 0.0) {
            b.turn->z = 0.0f;
        }
    }
}

void ObjectUnsetIsInSafePosition(PedPhysicsWorld& world, std::int32_t entity) {
    PedPhysicsObject& o = world.Object(entity);
    const auto negate = [](Vector3& v) { v = {v.x * -1.0f, v.y * -1.0f, v.z * -1.0f}; };
    negate(o.moveSpeed);
    negate(o.turnSpeed);
    ObjectApplySpeed(world, entity);
    negate(o.moveSpeed);
    negate(o.turnSpeed);
    o.entityFlags &= ~PedEntityFlag::kIsInSafePosition;
}

void ObjectSetIsStatic(PedPhysicsObject& object, const Matrix& matrix, bool isStatic) {
    object.entityFlags = (object.entityFlags & ~PedEntityFlag::kIsStatic) | (isStatic ? PedEntityFlag::kIsStatic : 0u);
    if (!isStatic && (object.physicalFlags & PedPhysicalFlag::kDisableMoveForce) != 0 &&
        object.doorStartAngle < -1000.0f) {
        object.doorStartAngle = static_cast<float>(Heading(matrix));
    }
    object.physicalFlags &= ~PedPhysicalFlag::kDoorHitEndStop;
}

void AddToMovingList(PedPhysicsWorld& world, std::int32_t entity) {
    world.AddToMovingList(entity);
}

void RemoveFromMovingList(PedPhysicsWorld& world, std::int32_t entity) {
    PedPhysicsAccess::RemoveMoving(world, entity);
}

void AddCollisionRecord(PedPhysicsWorld& world, Body& b, std::int32_t with) {
    if (b.ped) {
        Record(*b.ped, world.timeInMilliseconds, with);
    } else if (b.vehicle) {
        // 0x5434A7: two vehicles also set CVehicle +0x45C; the ped is not a vehicle.
        Record(*b.vehicle, world.timeInMilliseconds, with);
    } else {
        Record(*b.object, world.timeInMilliseconds, with);
    }
}

void SetDamagedPieceRecord(PedPhysicsWorld&, Body& b, float intensity, std::int32_t with, const Body* other,
                           const ColPoint& point, float distanceMult) {
    const bool taken = b.ped       ? DamageRecord(*b.ped, intensity, with, point, distanceMult)
                       : b.vehicle ? DamageRecord(*b.vehicle, intensity, with, point, distanceMult)
                                   : DamageRecord(*b.object, intensity, with, point, distanceMult);
    if (!taken) {
        return;
    }
    if (b.object && point.surfaceB == kSurfaceDamages) {
        b.object->objectFlags |= kObjectDamaged;
    } else if (other && other->object && point.surfaceA == kSurfaceDamages) {
        other->object->objectFlags |= kObjectDamaged;
    }
}

}
