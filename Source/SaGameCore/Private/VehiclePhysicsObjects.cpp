#include "VehiclePhysicsInternal.h"
#include "ObjectDamage.h"

#include "ObjectPhysicsInternal.h"

// The car against the world's CObjects, from the gta_sa.exe 1.0 US disassembly with
// gta-reversed afbc26d7 as the map of names: the object list of
// CPhysical::ProcessCollisionSectorList (0x54BA60) and ProcessShiftSectorList (0x546670) with a
// vehicle as `this`, CVehicle::SpecialEntityPreCollisionStuff (0x6D6640) for an object, the
// two-body response (0x54BD19..0x54C944) through the object port's CPhysical routines with the
// car as a body, and the vehicle-against-object tail (0x54C64C: CObject::ObjectDamage by the
// car). docs/notes/vehicle-ingame.ru.md lists what is left out.
namespace sa::vehphys {

namespace {

using objphys::Body;

constexpr std::uint8_t kWeaponRammedByCar = 50;  // WEAPON_RAMMEDBYCAR (0x32)

bool InRange(std::uint8_t piece) { return piece >= 13 && piece <= 16; }

// The car as a CPhysical body of the object port's routines.
Body CarBody(VehiclePhysicsState& car) {
    Body b;
    b.id = kVehiclePhysicsVehicle;
    b.m = &car.matrix;
    b.move = &car.moveSpeed;
    b.turn = &car.turnSpeed;
    b.frictionMove = &car.frictionMoveSpeed;
    b.frictionTurn = &car.frictionTurnSpeed;
    b.mass = &car.mass;
    b.turnMass = &car.turnMass;
    b.elasticity = &car.elasticity;
    b.entityFlags = &car.entityFlags;
    b.physicalFlags = &car.physicalFlags;
    b.centreOfMass = car.centreOfMass;
    b.carIdentity = &car;  // the sounds see a vehicle (CAudioEngine::ReportCollision)
    return b;
}

// CPhysical::SetDamagedPieceRecord (0x5428C0) on the car against an object.
void CarDamageRecord(VehiclePhysicsState& car, float intensity, std::int32_t entity, const ColPoint& point,
                     float distanceMult) {
    if (intensity > car.damageIntensity) {
        car.damageIntensity = intensity;
        car.pieceType = point.pieceA;
        car.damageEntity = entity;
        car.lastCollisionPosn = point.point;
        car.lastCollisionImpactVelocity = {distanceMult * point.normal.x, distanceMult * point.normal.y,
                                           distanceMult * point.normal.z};
    }
}

struct Pre {
    bool disabled{};
    bool ignored{};
    bool unableToMove{};
    bool stuck{};
};

// CVehicle::SpecialEntityPreCollisionStuff (0x6D6640) with an object as the other physical.
// A car is never knocked off a bike, attached, towing or an RC car here.
Pre PreCollision(Context& c, PedPhysicsObject& o, const Body& e, bool ignoreStuck) {
    Pre r;
    VehiclePhysicsState& car = c.car;
    PedPhysicsWorld& objects = *c.world.objects;
    if (o.entityIgnoredCollision == kVehiclePhysicsVehicle) {
        r.ignored = true;
        car.physicalFlags |= VehiclePhysicalFlag::kSkipLineCol;
        return r;
    }
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableCollisionForce) != 0 &&
        e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        r.disabled = true;
        return r;
    }
    const bool carStuck = (car.entityFlags & VehicleEntityFlag::kIsStuck) != 0;
    const bool objectStuck = (o.entityFlags & PedEntityFlag::kIsStuck) != 0;
    if (e.Has(PedPhysicalFlag::kDisableZ | PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) {
        // IsImmovable: doors, hanging and pool objects.
        if (ignoreStuck) {
            r.ignored = true;
        } else if (carStuck || objectStuck) {
            r.stuck = true;
        }
        return r;
    }
    const Matrix& m = *e.m;
    if ((o.objectFlags & PedObjectFlag::kIsLampPost) != 0 && m.up.z < 0.66f) {
        // CObject::IsFallenLampPost: the car drives through a knocked-down lamp post.
        r.disabled = true;
        o.entityIgnoredCollision = kVehiclePhysicsVehicle;
        return r;
    }
    const bool exploded = (o.objectFlags & PedObjectFlag::kIsExploded) != 0;
    const bool isStatic = (o.entityFlags & (PedEntityFlag::kIsStatic | PedEntityFlag::kIsStaticWaitingForCollision)) != 0;
    if (o.objectType == 3 || exploded || !isStatic) {
        // A loose small object (bounding box below 1 m) the car is above, or that lies below
        // the car's floor, is driven over (not a construction vehicle, not CanBeSmashed).
        const ColModel& col = objects.World().Model(objects.World().BuildingAt(e.id).model);
        if (o.colDamageEffect < 20 && col.boxMax.x < 1.0f && col.boxMax.y < 1.0f && col.boxMax.z < 1.0f) {
            const Vector3 size{col.boxMax.x - col.boxMin.x, col.boxMax.y - col.boxMin.y, col.boxMax.z - col.boxMin.z};
            const Vector3 top = TransformPoint(m, size);
            if (car.matrix.position.z > top.z) {
                r.ignored = true;
            } else if (TransformPoint(Invert(car.matrix), top).z < 0.0f) {
                r.ignored = true;
            }
        }
    }
    if (!r.ignored && !r.disabled && !r.stuck && objectStuck) {
        r.unableToMove = true;
    }
    return r;
}

// The two-body response (0x54BD19..0x54C944) with the car as `this` and an object.
bool TwoBody(Context& c, std::int32_t entity, const Pre& pre, bool& result, float& entityMax) {
    auto& world = c.world;
    PedPhysicsWorld& objects = *world.objects;
    SetScanCode(world, entity);
    const int count = ProcessEntityCollision(c, entity, world.colPoints);
    if (count <= 0) {
        return false;
    }
    c.objectTouched = true;  // 0x54BD3C: without points the exe goes to the next entity
    VehiclePhysicsState& car = c.car;
    Body b = CarBody(car);
    Body e = objphys::ObjectBody(objects, entity);
    float& thisIntensity = c.thisIntensity;
    float& entityIntensity = c.entityIntensity;
    float thisMax = 0.0f;
    int soft = 0;
    const auto soften = [&](ColPoint& point) {
        ++soft;
        objphys::ApplySoftCollisionTwo(objects, b, e, point, thisIntensity, entityIntensity);
        if (InRange(point.pieceB)) {
            objphys::SetDamagedPieceRecord(objects, e, entityIntensity, kVehiclePhysicsVehicle, &b, point, -1.0f);
        }
    };
    const auto collide = [&](ColPoint& point) {
        if (!objphys::ApplyCollisionTwo(objects, b, e, point, thisIntensity, entityIntensity)) {
            return false;
        }
        thisMax = thisIntensity > thisMax ? thisIntensity : thisMax;
        entityMax = entityIntensity > entityMax ? entityIntensity : entityMax;
        CarDamageRecord(car, thisIntensity, entity, point, 1.0f);
        objphys::SetDamagedPieceRecord(objects, e, entityIntensity, kVehiclePhysicsVehicle, &b, point, -1.0f);
        return true;
    };
    const auto rub = [&](const ColPoint& point) {
        const float friction = world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB) / static_cast<float>(count);
        if (e.Static()) {
            if (objphys::ApplyFriction(objects, b, friction, point)) {
                car.entityFlags |= VehicleEntityFlag::kHasContacted;
            }
        } else if (objphys::ApplyFrictionTwo(objects, b, e, friction, point)) {
            car.entityFlags |= VehicleEntityFlag::kHasContacted;
            *e.entityFlags |= PedEntityFlag::kHasContacted;
        }
    };
    const bool thisContacted = (car.entityFlags & VehicleEntityFlag::kHasContacted) != 0;
    const bool entityContacted = (*e.entityFlags & PedEntityFlag::kHasContacted) != 0;
    if (thisContacted && entityContacted) {
        for (int i = 0; i < count; ++i) {
            ColPoint& point = world.colPoints[static_cast<std::size_t>(i)];
            if (pre.stuck || InRange(point.pieceA) || InRange(point.pieceB)) {
                soften(point);
                continue;
            }
            collide(point);
        }
    } else if (thisContacted || entityContacted) {
        Body& side = thisContacted ? b : e;
        const Vector3 savedMove = *side.frictionMove, savedTurn = *side.frictionTurn;
        *side.entityFlags &= ~PedEntityFlag::kHasContacted;
        *side.frictionMove = {};
        *side.frictionTurn = {};
        for (int i = 0; i < count; ++i) {
            ColPoint& point = world.colPoints[static_cast<std::size_t>(i)];
            if (pre.stuck || InRange(point.pieceA) || InRange(point.pieceB)) {
                soften(point);
                continue;
            }
            if (collide(point)) {
                rub(point);
            }
        }
        if ((*side.entityFlags & PedEntityFlag::kHasContacted) == 0) {
            *side.entityFlags |= PedEntityFlag::kHasContacted;
            *side.frictionMove = savedMove;
            *side.frictionTurn = savedTurn;
        }
    } else {
        for (int i = 0; i < count; ++i) {
            ColPoint& point = world.colPoints[static_cast<std::size_t>(i)];
            if (pre.stuck || InRange(point.pieceA)) {  // 0x54C40C: pieceA twice, pieceB never
                soften(point);
                continue;
            }
            if (collide(point)) {
                rub(point);
            }
        }
    }
    PedPhysicsObject& eo = objects.Object(entity);
    if (eo.status == kStatusSimple) {
        eo.status = kStatusPhysics;
    }
    if (world.secondShift) {
        result = true;
        return false;
    }
    return count > soft;
}

// 0x54C64C: an object the car hits takes damage (CObject::ObjectDamage, WEAPON_RAMMEDBYCAR):
// with a damage effect above an intensity of 20, or, for the effects from 20 on (smash on
// touch), 50 when the object stands above the car's floor.
void ObjectRammed(Context& c, std::int32_t entity, float intensity) {
    PedPhysicsWorld& objects = *c.world.objects;
    PedPhysicsObject& o = objects.Object(entity);
    if ((o.entityFlags & PedEntityFlag::kUsesCollision) == 0) {
        return;
    }
    const ColPoint& first = c.world.colPoints[0];
    if (o.colDamageEffect != 0 && intensity > 20.0f) {
        ReportObjectDamage(objects, {entity, intensity, first.point, first.normal, kWeaponRammedByCar, kVehiclePhysicsVehicle});
        return;
    }
    if (o.colDamageEffect < 20) {
        return;
    }
    // 0x54C6AE..0x54C77B: the object's top (its matrix times the size of its collision box);
    // smashed when the car is above that top or the top lies below the car's floor plane.
    const auto& placed = objects.World().BuildingAt(entity);
    const ColModel& col = objects.World().Model(placed.model);
    const Vector3 size{col.boxMax.x - col.boxMin.x, col.boxMax.y - col.boxMin.y, col.boxMax.z - col.boxMin.z};
    const Vector3 top = TransformPoint(placed.matrix, size);
    bool damage = c.car.matrix.position.z > top.z;
    if (!damage) {
        damage = TransformPoint(Invert(c.car.matrix), top).z < 0.0f;
    }
    if (damage) {
        ReportObjectDamage(objects, {entity, 50.0f, first.point, first.normal, kWeaponRammedByCar, kVehiclePhysicsVehicle});
    }
}

}  // namespace

int VisitObject(Context& c, std::int32_t entity, const Vector3& centre, float radius, bool& result) {
    auto& world = c.world;
    PedPhysicsWorld& objects = *world.objects;
    auto& collision = world.World();
    VehiclePhysicsState& car = c.car;
    if (!collision.BuildingAt(entity).usesCollision) {
        return 0;
    }
    PedPhysicsObject& o = objects.Object(entity);
    if ((o.entityFlags & PedEntityFlag::kUsesCollision) == 0 || ScanCodeCurrent(world, entity)) {
        return 0;
    }
    // The objects step with the ped's world; their routines read its time.
    objects.timeStep = world.timeStep;
    objects.stepRate = world.stepRate;
    objects.timeInMilliseconds = world.timeInMilliseconds;
    if (!pedphys::BuildingIsTouching(collision, entity, centre, radius)) {
        if (o.entityIgnoredCollision == kVehiclePhysicsVehicle) {
            o.entityIgnoredCollision = -1;
        }
        return 0;
    }
    car.physicalFlags &= ~VehiclePhysicalFlag::kSkipLineCol;
    Body e = objphys::ObjectBody(objects, entity);
    const Pre pre = PreCollision(c, o, e, false);
    if ((car.entityFlags & VehicleEntityFlag::kUsesCollision) == 0 || pre.ignored || pre.disabled) {
        SetScanCode(world, entity);
        if (!pre.disabled) {
            const int count = ProcessEntityCollision(c, entity, world.colPoints);
            if ((car.physicalFlags & VehiclePhysicalFlag::kForceHitReturnFalse) != 0 && !pre.ignored && count > 0) {
                return 1;
            }
        }
        return 0;
    }
    float intensity = 0.0f;
    bool stop;
    if (e.Has(PedPhysicalFlag::kCollidable) || pre.unableToMove) {
        SetScanCode(world, entity);
        stop = OneBodyResponse(c, entity, pre.stuck, result, intensity);
        ObjectRammed(c, entity, intensity);
    } else {
        c.objectTouched = false;
        stop = TwoBody(c, entity, pre, result, intensity);
        if (c.objectTouched) {
            ObjectRammed(c, entity, intensity);
        }
    }
    return stop ? 1 : 0;
}

void ShiftObject(Context& c, std::int32_t entity, const Vector3& centre, float radius, Vector3& shift,
                 float& maxDepth, std::uint32_t& accepted) {
    auto& world = c.world;
    PedPhysicsWorld& objects = *world.objects;
    auto& collision = world.World();
    VehiclePhysicsState& car = c.car;
    if (ScanCodeCurrent(world, entity) || !collision.BuildingAt(entity).usesCollision) {
        return;
    }
    PedPhysicsObject& o = objects.Object(entity);
    if ((o.entityFlags & PedEntityFlag::kUsesCollision) == 0) {
        return;
    }
    Body e = objphys::ObjectBody(objects, entity);
    // 0x5467A2: after hitting a wall a vehicle shifts only against objects that cannot be pushed.
    if ((car.entityFlags & VehicleEntityFlag::kHasHitWall) != 0 && !e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        return;
    }
    if (!pedphys::BuildingIsTouching(collision, entity, centre, radius)) {
        return;
    }
    const Pre pre = PreCollision(c, o, e, true);
    if (pre.ignored || pre.disabled) {
        return;
    }
    SetScanCode(world, entity);
    const int count = ProcessEntityCollision(c, entity, world.shiftColPoints);
    for (int i = 0; i < count; ++i) {
        const ColPoint& point = world.shiftColPoints[static_cast<std::size_t>(i)];
        if (!(point.depth > 0.0f) || InRange(point.pieceB)) {
            continue;
        }
        ++accepted;
        shift = {shift.x + point.normal.x, shift.y + point.normal.y, shift.z + point.normal.z};
        if (point.depth > maxDepth) {
            maxDepth = point.depth;
        }
    }
}

}
