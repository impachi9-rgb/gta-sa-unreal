#include "VehiclePhysicsInternal.h"

#include "ObjectPhysicsInternal.h"

// The car against the peds of the world's ped lists, from the gta_sa.exe 1.0 US disassembly with
// gta-reversed afbc26d7 as the map of names: the ped list of
// CPhysical::ProcessCollisionSectorList (0x54BA60) and ProcessShiftSectorList (0x546670) with a
// vehicle as `this`, CVehicle::SpecialEntityPreCollisionStuff (0x6D6640) for a ped,
// CAutomobile::ProcessEntityCollision (0x6ACE70) against a ped (no suspension lines), the
// two-body response (0x54BD19..0x54C944) through the object port's CPhysical routines with the
// car as a body, and the vehicle-against-ped tail (0x54C586: CPed::KillPedWithCar, handed to
// VehiclePhysicsWorld::pedHit). docs/notes/car-hits-ped.ru.md lists what is left out.
namespace sa::vehphys {

namespace {

using objphys::Body;

bool InRange(std::uint8_t piece) { return piece >= 13 && piece <= 16; }

// The car as a CPhysical body of the object port's routines; its id is the CollisionWorld
// entity the ped's fields name (m_standingOnEntity, the collision record).
Body CarBody(VehiclePhysicsState& car) {
    Body b;
    b.id = car.worldEntity;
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

// CPhysical::SetDamagedPieceRecord (0x5428C0) on the car against the ped.
void CarDamageRecord(VehiclePhysicsState& car, std::int32_t ped, float intensity, const ColPoint& point,
                     float distanceMult) {
    if (intensity > car.damageIntensity) {
        car.damageIntensity = intensity;
        car.pieceType = point.pieceA;
        car.damageEntity = ped;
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

// CVehicle::SpecialEntityPreCollisionStuff (0x6D6640) with a ped as the other physical. The car
// is no flyer, attached to nothing and ignores no entity itself.
Pre PreCollision(Context& c, const PedPhysicsState& ped, bool ignoreStuck) {
    Pre r;
    VehiclePhysicsState& car = c.car;
    // 0x6D666E: the ped is getting out of this very vehicle (bKnockedOffBike, m_pVehicle).
    if ((ped.pedFlags[1] & 0x80000000u) != 0 && ped.vehicle >= 0 && ped.vehicle == car.worldEntity) {
        r.disabled = true;
        return r;
    }
    // 0x6D66C9: the ped ignores the vehicle (it was knocked down by it).
    if (ped.entityIgnoredCollision >= 0 && ped.entityIgnoredCollision == car.worldEntity) {
        r.ignored = true;
        car.physicalFlags |= VehiclePhysicalFlag::kSkipLineCol;
        return r;
    }
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableCollisionForce) != 0 &&
        (ped.physicalFlags & PedPhysicalFlag::kDisableCollisionForce) != 0) {
        r.disabled = true;
        return r;
    }
    const bool carStuck = (car.entityFlags & VehicleEntityFlag::kIsStuck) != 0;
    const bool pedStuck = (ped.entityFlags & PedEntityFlag::kIsStuck) != 0;
    if ((ped.physicalFlags &
         (PedPhysicalFlag::kDisableZ | PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) != 0) {
        // 0x6D69E4.
        if (ignoreStuck) {
            r.ignored = true;
        } else if (carStuck || pedStuck) {
            r.stuck = true;
        }
        return r;
    }
    // 0x6D697C: an RC vehicle (MI_RCBANDIT 0x1B9, MI_RCTIGER 0x234, MI_RCCAM 0x252) drives
    // through peds.
    if (car.modelId == 0x1B9 || car.modelId == 0x234 || car.modelId == 0x252) {
        r.ignored = true;
        car.physicalFlags |= VehiclePhysicalFlag::kSkipLineCol;
        return r;
    }
    r.unableToMove = pedStuck; // 0x6D69AC
    return r;
}

// CEntity::GetIsTouching (0x5344B0) of the ped against the car's bounding sphere.
bool PedIsTouching(PedPhysicsWorld& peds, const PedPhysicsState& ped, const Vector3& centre, float radius) {
    const ColModel& col = peds.PedColModel();
    const Vector3 b = TransformPoint(ped.matrix, col.sphereCentre);
    const float total = col.sphereRadius + radius;
    const float dx = b.x - centre.x, dy = b.y - centre.y, dz = b.z - centre.z;
    return dz * dz + dx * dx + dy * dy < total * total;
}

bool PedScanned(VehiclePhysicsWorld& world, const PedPhysicsState& ped) {
    return VehiclePhysicsAccess::PedScanCode(world, ped.worldId) == VehiclePhysicsAccess::ScanCode(world);
}
void SetPedScanned(VehiclePhysicsWorld& world, const PedPhysicsState& ped) {
    VehiclePhysicsAccess::PedScanCode(world, ped.worldId) = VehiclePhysicsAccess::ScanCode(world);
}

// CAutomobile::ProcessEntityCollision (0x6ACE70) against a ped: the suspension lines are hidden
// (0x6ACFA2), so no wheel touches it; both record the other; a ped is no wall.
int ProcessPedCollision(Context& c, PedPhysicsState& ped, std::array<ColPoint, 32>& points) {
    auto& world = c.world;
    VehiclePhysicsState& car = c.car;
    PedPhysicsWorld& peds = *world.pedWorld;
    if (car.kind != VehicleKind::Automobile) {
        // CBike::ProcessEntityCollision and a boat's CPhysical::ProcessEntityCollision against a
        // ped are not ported.
        ++world.unportedPaths;
        return 0;
    }
    if (car.status != kStatusSimple) {
        car.vehicleFlags |= VehicleFlag::kVehicleColProcessed;
    }
    const int count = ProcessColModels(car.matrix, car.collisionWithoutLines, ped.matrix, peds.PedColModel(), points,
                                       nullptr, nullptr, false);
    if (count <= 0) {
        return count;
    }
    AddCollisionRecord(c, ped.worldId);
    Body e = objphys::PedBody(ped);
    objphys::AddCollisionRecord(peds, e, car.worldEntity);
    return count;
}

// The two-body response (0x54BD19..0x54C944) with the car as `this` and the ped, then the tail
// for a ped (0x54C586).
bool TwoBody(Context& c, PedPhysicsState& ped, const Pre& pre, bool& result) {
    auto& world = c.world;
    PedPhysicsWorld& peds = *world.pedWorld;
    SetPedScanned(world, ped);
    const int count = ProcessPedCollision(c, ped, world.colPoints);
    if (count <= 0) {
        return false;
    }
    VehiclePhysicsState& car = c.car;
    Body b = CarBody(car);
    Body e = objphys::PedBody(ped);
    float& thisIntensity = c.thisIntensity;
    float& entityIntensity = c.entityIntensity;
    float thisMax = 0.0f, entityMax = 0.0f;
    int soft = 0;
    const auto soften = [&](ColPoint& point) {
        ++soft;
        objphys::ApplySoftCollisionTwo(peds, b, e, point, thisIntensity, entityIntensity);
        if (InRange(point.pieceB)) {
            objphys::SetDamagedPieceRecord(peds, e, entityIntensity, car.worldEntity, &b, point, -1.0f);
        }
    };
    const auto collide = [&](ColPoint& point) {
        if (!objphys::ApplyCollisionTwo(peds, b, e, point, thisIntensity, entityIntensity)) {
            return false;
        }
        thisMax = thisIntensity > thisMax ? thisIntensity : thisMax;
        entityMax = entityIntensity > entityMax ? entityIntensity : entityMax;
        CarDamageRecord(car, ped.worldId, thisIntensity, point, 1.0f);
        objphys::SetDamagedPieceRecord(peds, e, entityIntensity, car.worldEntity, &b, point, -1.0f);
        return true;
    };
    // CPhysical::ApplyFriction with two bodies (0x545980): a vehicle does not rub on a ped
    // (0x545EE9 returns false, as a ped does not rub on a vehicle, 0x545BC1).
    const auto rub = [](const ColPoint&) {};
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
    // 0x54C586: the vehicle knocks the ped down (CPed::KillPedWithCar with the ped's largest
    // intensity of the pass); the player only when it is against a wall and the vehicle moves
    // (|v|^2 > 0.0025).
    const bool player = ped.pedType == 0 || ped.pedType == 1;
    if (world.pedHit && (!player || (ped.HasHitWall() && SquaredXYZ(car.moveSpeed) > 0.0025f))) {
        world.pedHit(car, ped, entityMax);
    }
    if (world.secondShift) {
        result = true;
        return false;
    }
    return count > soft;
}

}  // namespace

int VisitPed(Context& c, PedPhysicsState& ped, const Vector3& centre, float radius, bool& result) {
    auto& world = c.world;
    PedPhysicsWorld& peds = *world.pedWorld;
    VehiclePhysicsState& car = c.car;
    if ((ped.entityFlags & PedEntityFlag::kUsesCollision) == 0 || PedScanned(world, ped)) {
        return 0;
    }
    // The ped's CPhysical routines read its world's time.
    peds.timeStep = world.timeStep;
    peds.stepRate = world.stepRate;
    peds.timeInMilliseconds = world.timeInMilliseconds;
    if (!PedIsTouching(peds, ped, centre, radius)) {
        // 0x54CF6A: out of reach the ped stops ignoring the vehicle.
        if (ped.entityIgnoredCollision >= 0 && ped.entityIgnoredCollision == car.worldEntity) {
            ped.entityIgnoredCollision = -1;
        }
        return 0;
    }
    car.physicalFlags &= ~VehiclePhysicalFlag::kSkipLineCol;
    const Pre pre = PreCollision(c, ped, false);
    if ((car.entityFlags & VehicleEntityFlag::kUsesCollision) == 0 || pre.ignored || pre.disabled) {
        SetPedScanned(world, ped);
        if (!pre.disabled) {
            const int count = ProcessPedCollision(c, ped, world.colPoints);
            if ((car.physicalFlags & VehiclePhysicalFlag::kForceHitReturnFalse) != 0 && !pre.ignored && count > 0) {
                return 1;
            }
        }
        return 0;
    }
    if ((ped.physicalFlags & PedPhysicalFlag::kCollidable) != 0 || pre.unableToMove) {
        // 0x54C94B: a ped that cannot move (it is stuck) is a wall to the car - the one-body
        // response, without the tail that knocks the ped down.
        SetPedScanned(world, ped);
        const int count = ProcessPedCollision(c, ped, world.colPoints);
        float intensity = 0.0f;
        return OneBodyPoints(c, count, ped.worldId, pre.stuck, result, intensity) ? 1 : 0;
    }
    return TwoBody(c, ped, pre, result) ? 1 : 0;
}

void ShiftPed(Context& c, PedPhysicsState& ped, const Vector3& centre, float radius, Vector3& shift,
              float& maxDepth, std::uint32_t& accepted) {
    auto& world = c.world;
    PedPhysicsWorld& peds = *world.pedWorld;
    VehiclePhysicsState& car = c.car;
    if (PedScanned(world, ped) || (ped.entityFlags & PedEntityFlag::kUsesCollision) == 0) {
        return;
    }
    // 0x5467A2: after hitting a wall a vehicle shifts only against buildings and objects that
    // cannot be pushed, never against a ped.
    if ((car.entityFlags & VehicleEntityFlag::kHasHitWall) != 0) {
        return;
    }
    if (!PedIsTouching(peds, ped, centre, radius)) {
        return;
    }
    const Pre pre = PreCollision(c, ped, true);
    if (pre.ignored || pre.disabled) {
        return;
    }
    SetPedScanned(world, ped);
    const int count = ProcessPedCollision(c, ped, world.shiftColPoints);
    for (int i = 0; i < count; ++i) {
        const ColPoint& point = world.shiftColPoints[static_cast<std::size_t>(i)];
        if (!(point.depth > 0.0f) || InRange(point.pieceB)) {
            continue;
        }
        ++accepted;
        // 0x546978: a vehicle is not pushed down by a ped under it (the normal's z is taken
        // times 0).
        const float z = point.normal.z < 0.0f ? point.normal.z * 0.0f : point.normal.z;
        shift = {shift.x + point.normal.x, shift.y + point.normal.y, shift.z + z};
        if (point.depth > maxDepth) {
            maxDepth = point.depth;
        }
    }
}

}
