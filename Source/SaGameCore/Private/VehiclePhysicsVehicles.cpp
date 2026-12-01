#include "VehiclePhysicsInternal.h"

#include "ObjectPhysicsInternal.h"

// An automobile against the other vehicles of the world's vehicle lists, from the gta_sa.exe
// 1.0 US disassembly with gta-reversed afbc26d7 as the map of names: the vehicle list (+0) of
// CPhysical::ProcessCollisionSectorList (0x54BA60) and ProcessShiftSectorList (0x546670) with a
// vehicle as `this`, CVehicle::SpecialEntityPreCollisionStuff (0x6D6640) for a vehicle,
// CAutomobile::ProcessEntityCollision (0x6ACE70) against a vehicle, CPhysical::AddCollisionRecord
// (0x543490) of two vehicles, the two-body response (0x54BD19..0x54C944) through the object
// port's CPhysical routines with both cars as bodies and CPhysical::UnsetIsInSafePosition
// (0x548320) of the vehicle that was hit. docs/notes/traffic-collide.ru.md lists what is left out.
namespace sa::vehphys {

namespace {

using objphys::Body;

bool InRange(std::uint8_t piece) { return piece >= 13 && piece <= 16; }

bool CollidesWithVehicles(const VehiclePhysicsState& car) {
    return car.kind == VehicleKind::Automobile || IsBike(car);
}

// MI_RCBANDIT, MI_RCTIGER and MI_RCCAM (0x6D6966, 0x6D697C).
bool IsRcModel(std::int32_t model) { return model == 0x1B9 || model == 0x234 || model == 0x252; }

// A vehicle as a CPhysical body of the object port's routines; its id is its CollisionWorld
// entity.
Body CarBody(VehiclePhysicsWorld& world, VehiclePhysicsState& car) {
    Body b;
    b.id = car.worldEntity;
    b.car = &car;
    b.carWorld = &world;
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
    return b;
}

// CPhysical::SetDamagedPieceRecord (0x5428C0) on a vehicle against another.
void CarDamageRecord(VehiclePhysicsState& car, std::int32_t entity, float intensity, const ColPoint& point,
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

// The routines of the object port read their world's time and count what they leave out there.
PedPhysicsWorld& Physicals(VehiclePhysicsWorld& world) {
    PedPhysicsWorld& physicals = world.objects ? *world.objects : *world.pedWorld;
    physicals.timeStep = world.timeStep;
    physicals.stepRate = world.stepRate;
    physicals.timeInMilliseconds = world.timeInMilliseconds;
    return physicals;
}

struct Pre {
    bool disabled{};
    bool ignored{};
    bool unableToMove{};
    bool stuck{};
};

// CVehicle::SpecialEntityPreCollisionStuff (0x6D6640) with a vehicle as the other physical.
// Neither is attached, towed or ignores an entity, and a vehicle model does not collide like a
// flyer's obstacle (0x6D66A5), so those tests never hold.
Pre PreCollision(Context& c, const VehiclePhysicsState& other, bool ignoreStuck) {
    Pre r;
    VehiclePhysicsState& car = c.car;
    if ((car.physicalFlags & VehiclePhysicalFlag::kDisableCollisionForce) != 0 &&
        (other.physicalFlags & VehiclePhysicalFlag::kDisableCollisionForce) != 0) {
        r.disabled = true;  // 0x6D6703
        return r;
    }
    const bool carStuck = (car.entityFlags & VehicleEntityFlag::kIsStuck) != 0;
    const bool otherStuck = (other.entityFlags & VehicleEntityFlag::kIsStuck) != 0;
    // 0x6D6711: a stuck vehicle goes through one that takes no collision force.
    if (carStuck && (other.physicalFlags & VehiclePhysicalFlag::kDisableCollisionForce) != 0 &&
        (other.physicalFlags & VehiclePhysicalFlag::kCollidable) == 0) {
        r.ignored = true;
        car.physicalFlags |= VehiclePhysicalFlag::kSkipLineCol;
        return r;
    }
    if ((other.physicalFlags & 0xE0u) != 0) {
        // 0x6D69E4: bDisableZ, bInfiniteMass or bDisableMoveForce.
        if (ignoreStuck) {
            r.ignored = true;
        } else if (carStuck || otherStuck) {
            r.stuck = true;
        }
        return r;
    }
    // 0x6D6966: an RC vehicle on either side drives through.
    if (IsRcModel(other.modelId) || IsRcModel(car.modelId)) {
        r.ignored = true;
        car.physicalFlags |= VehiclePhysicalFlag::kSkipLineCol;
        return r;
    }
    r.unableToMove = otherStuck;  // 0x6D69AC
    return r;
}

// CEntity::GetIsTouching (0x5344B0) of the other vehicle against the car's bounding sphere.
bool IsTouching(const VehiclePhysicsState& other, const Vector3& centre, float radius) {
    const Vector3 b = TransformPoint(other.matrix, other.collision.sphereCentre);
    const float total = other.collision.sphereRadius + radius;
    const float dx = b.x - centre.x, dy = b.y - centre.y, dz = b.z - centre.z;
    return dz * dz + dx * dx + dy * dy < total * total;
}

// CPhysical::AddCollisionRecord (0x543490) of two vehicles: an alarm that waits (0xFFFF) goes
// off on both (0x5434B8), then each records the other.
void AddVehicleCollisionRecords(Context& c, VehiclePhysicsState& other, std::int32_t entity) {
    VehiclePhysicsState& car = c.car;
    if (car.alarmState == 0xFFFF) {
        car.alarmState = 15000;
    }
    if (other.alarmState == 0xFFFF) {
        other.alarmState = 15000;
    }
    AddCollisionRecord(c, entity);
    Context o{c.world, other};
    AddCollisionRecord(o, car.worldEntity);
}

// CAutomobile::ProcessEntityCollision (0x6ACE70) against a vehicle: the suspension lines may
// rest on it; both record the other; a vehicle is no wall and gives no extra wheel contacts.
// A bike as `this` goes through CBike::ProcessEntityCollision (0x6BDEA0, bug 258).
int ProcessVehicleCollision(Context& c, VehiclePhysicsState& other, std::int32_t entity,
                            std::array<ColPoint, 32>& points) {
    auto& world = c.world;
    VehiclePhysicsState& car = c.car;
    if (IsBike(car)) {
        int wheels = 0;
        const int count = BikeProcessVehicleCollision(c, other, points, wheels);
        if (count > 0 || wheels > 0) {
            AddVehicleCollisionRecords(c, other, entity);
        }
        return count;
    }
    if (car.status != kStatusSimple) {
        car.vehicleFlags |= VehicleFlag::kVehicleColProcessed;
    }
    std::array<float, 4> touch = car.wheelsSuspensionCompression;
    const bool lines = (car.physicalFlags & (VehiclePhysicalFlag::kSkipLineCol | VehiclePhysicalFlag::kProcessingShift)) == 0;
    ColModel& col = lines ? car.collision : car.collisionWithoutLines;
    const int count = ProcessColModels(car.matrix, col, other.matrix, other.collision, points,
                                       world.lineColPoints.data(), touch.data(), false);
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
            car.contactSurface = world.lineColPoints[w].surfaceB;
            // 0x6AD0FE: the wheel takes the other vehicle's lighting; m_apWheelCollisionEntity /
            // m_vWheelCollisionPos, whose speed the wheels subtract in ProcessControl, are not
            // ported.
            car.collisionLighting[w] = other.collisionLighting[w];
            ++world.unportedPaths;
        }
    }
    if (count <= 0 && wheels <= 0) {
        return count;
    }
    AddVehicleCollisionRecords(c, other, entity);
    return count;
}

// The two-body response (0x54BD19..0x54C944) with the car as `this` and another vehicle.
bool TwoBody(Context& c, VehiclePhysicsState& other, std::int32_t entity, const Pre& pre, bool& result) {
    auto& world = c.world;
    SetScanCode(world, entity);
    const int count = ProcessVehicleCollision(c, other, entity, world.colPoints);
    if (count <= 0) {
        return false;
    }
    PedPhysicsWorld& physicals = Physicals(world);
    VehiclePhysicsState& car = c.car;
    Body b = CarBody(world, car);
    Body e = CarBody(world, other);
    float& thisIntensity = c.thisIntensity;
    float& entityIntensity = c.entityIntensity;
    int soft = 0;
    const auto soften = [&](ColPoint& point) {
        ++soft;
        objphys::ApplySoftCollisionTwo(physicals, b, e, point, thisIntensity, entityIntensity);
        if (InRange(point.pieceB)) {
            CarDamageRecord(other, car.worldEntity, entityIntensity, point, -1.0f);
        }
    };
    const auto collide = [&](ColPoint& point) {
        if (!objphys::ApplyCollisionTwo(physicals, b, e, point, thisIntensity, entityIntensity)) {
            return false;
        }
        CarDamageRecord(car, entity, thisIntensity, point, 1.0f);
        CarDamageRecord(other, car.worldEntity, entityIntensity, point, -1.0f);
        return true;
    };
    const auto rub = [&](const ColPoint& point) {
        float friction = world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB) / static_cast<float>(count);
        // 0x54BFE8: two vehicles, the one being stepped moving, rub in proportion to the impact.
        if (SquaredXYZ(car.moveSpeed) > 0.02f || SquaredXYZ(car.turnSpeed) > 0.01f) {
            friction = friction * 1.0f * thisIntensity;
        }
        if (e.Static()) {
            if (objphys::ApplyFriction(physicals, b, friction, point)) {
                car.entityFlags |= VehicleEntityFlag::kHasContacted;
            }
        } else if (objphys::ApplyFrictionTwo(physicals, b, e, friction, point)) {
            car.entityFlags |= VehicleEntityFlag::kHasContacted;
            other.entityFlags |= VehicleEntityFlag::kHasContacted;
        }
    };
    const bool thisContacted = (car.entityFlags & VehicleEntityFlag::kHasContacted) != 0;
    const bool entityContacted = (other.entityFlags & VehicleEntityFlag::kHasContacted) != 0;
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
        VehiclePhysicsState& side = thisContacted ? car : other;
        const Vector3 savedMove = side.frictionMoveSpeed, savedTurn = side.frictionTurnSpeed;
        side.entityFlags &= ~VehicleEntityFlag::kHasContacted;
        side.frictionMoveSpeed = {};
        side.frictionTurnSpeed = {};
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
        if ((side.entityFlags & VehicleEntityFlag::kHasContacted) == 0) {
            side.entityFlags |= VehicleEntityFlag::kHasContacted;
            side.frictionMoveSpeed = savedMove;
            side.frictionTurnSpeed = savedTurn;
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
    // 0x54C8E7: a vehicle on rails that was hit goes over to real physics
    // (CCarCtrl::SwitchVehicleToRealPhysics is the host's).
    if (other.status == kStatusSimple) {
        other.status = kStatusPhysics;
    }
    if (world.secondShift) {
        result = true;
        return false;
    }
    return count > soft;
}

}  // namespace

void CarUnsetIsInSafePosition(VehiclePhysicsWorld& world, VehiclePhysicsState& car) {
    const auto negate = [](Vector3& v) { v = {v.x * -1.0f, v.y * -1.0f, v.z * -1.0f}; };
    negate(car.moveSpeed);
    negate(car.turnSpeed);
    Context c{world, car};
    ApplySpeed(c);
    negate(car.moveSpeed);
    negate(car.turnSpeed);
    car.entityFlags &= ~VehicleEntityFlag::kIsInSafePosition;
}

}

namespace sa {

void VehiclePhysicsWorld::StepOnRails(VehiclePhysicsState& car) {
    car.numContactWheels = 4;
    car.numDriveWheelsOnGroundLastFrame = car.numDriveWheelsOnGround;
    car.numDriveWheelsOnGround = 4;
    const float turned = vehphys::ProcessWheelRotation(0, car.matrix.forward, car.moveSpeed, 0.35f);
    for (float& rotation : car.wheelRotation) {
        rotation += turned;
    }
}

bool VehiclePhysicsWorld::SimpleCarTouchesVehicle(VehiclePhysicsState& car) {
    if (!vehicleAt || (car.entityFlags & VehicleEntityFlag::kUsesCollision) == 0) {
        return false;
    }
    const Vector3 centre = TransformPoint(car.matrix, car.collision.sphereCentre);
    const float radius = car.collision.sphereRadius;
    for (std::int32_t y = pedphys::Sector(centre.y - radius); y <= pedphys::Sector(centre.y + radius); ++y) {
        for (std::int32_t x = pedphys::Sector(centre.x - radius); x <= pedphys::Sector(centre.x + radius); ++x) {
            for (const std::int32_t entity : world_.RepeatSectorVehicles(x, y)) {
                VehiclePhysicsState* other = vehicleAt(entity);
                if (!other || other == &car || (other->entityFlags & VehicleEntityFlag::kUsesCollision) == 0) {
                    continue;
                }
                const Vector3 b = TransformPoint(other->matrix, other->collision.sphereCentre);
                const float total = other->collision.sphereRadius + radius;
                const float dx = b.x - centre.x, dy = b.y - centre.y, dz = b.z - centre.z;
                if (!(dz * dz + dx * dx + dy * dy < total * total)) {
                    continue;
                }
                if (ProcessColModels(car.matrix, car.collisionWithoutLines, other->matrix, other->collision, colPoints,
                                     nullptr, nullptr, false) > 0) {
                    return true;
                }
            }
        }
    }
    return false;
}

}

namespace sa::vehphys {

VehiclePhysicsState* OtherVehicle(VehiclePhysicsWorld& world, std::int32_t entity) {
    if (!world.vehicleAt || entity < 0 || world.World().KindAt(entity) != CollisionWorld::EntityKind::Vehicle) {
        return nullptr;
    }
    return world.vehicleAt(entity);
}

int VisitVehicle(Context& c, std::int32_t entity, const Vector3& centre, float radius, bool& result) {
    auto& world = c.world;
    VehiclePhysicsState& car = c.car;
    VehiclePhysicsState* other = world.vehicleAt(entity);
    // A boat's CPhysical::ProcessEntityCollision against a vehicle is not ported: automobiles
    // and bikes collide with the vehicles themselves.
    if (!other || other == &car || !CollidesWithVehicles(car)) {
        return 0;
    }
    if ((other->entityFlags & VehicleEntityFlag::kUsesCollision) == 0 || ScanCodeCurrent(world, entity)) {
        return 0;
    }
    if (!IsTouching(*other, centre, radius)) {
        return 0;
    }
    car.physicalFlags &= ~VehiclePhysicalFlag::kSkipLineCol;
    const Pre pre = PreCollision(c, *other, false);
    if ((car.entityFlags & VehicleEntityFlag::kUsesCollision) == 0 || pre.ignored || pre.disabled) {
        SetScanCode(world, entity);
        if (!pre.disabled) {
            const int count = ProcessVehicleCollision(c, *other, entity, world.colPoints);
            if ((car.physicalFlags & VehiclePhysicalFlag::kForceHitReturnFalse) != 0 && !pre.ignored && count > 0) {
                return 1;
            }
        }
        return 0;
    }
    if ((other->physicalFlags & VehiclePhysicalFlag::kCollidable) != 0 || pre.unableToMove) {
        // 0x54C94B: a vehicle that cannot move is a wall to the car - the one-body response.
        SetScanCode(world, entity);
        const int count = ProcessVehicleCollision(c, *other, entity, world.colPoints);
        float intensity = 0.0f;
        return OneBodyPoints(c, count, entity, pre.stuck, result, intensity) ? 1 : 0;
    }
    return TwoBody(c, *other, entity, pre, result) ? 1 : 0;
}

void ShiftVehicle(Context& c, std::int32_t entity, const Vector3& centre, float radius, Vector3& shift,
                  float& maxDepth, std::uint32_t& accepted) {
    auto& world = c.world;
    VehiclePhysicsState& car = c.car;
    VehiclePhysicsState* other = world.vehicleAt(entity);
    if (!other || other == &car || !CollidesWithVehicles(car)) {
        return;
    }
    if (ScanCodeCurrent(world, entity) || (other->entityFlags & VehicleEntityFlag::kUsesCollision) == 0) {
        return;
    }
    // 0x5467A2: after hitting a wall a vehicle shifts only against buildings and objects that
    // cannot be pushed, never against a vehicle.
    if ((car.entityFlags & VehicleEntityFlag::kHasHitWall) != 0) {
        return;
    }
    if (!IsTouching(*other, centre, radius)) {
        return;
    }
    const Pre pre = PreCollision(c, *other, true);
    if (pre.ignored || pre.disabled) {
        return;
    }
    SetScanCode(world, entity);
    const int count = ProcessVehicleCollision(c, *other, entity, world.shiftColPoints);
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
