#include "EntityLighting.h"
#include "ObjectPhysicsInternal.h"

#include <algorithm>
#include <bit>

// Ported from the gta_sa.exe 1.0 US disassembly (x87 at single precision, so each
// operation rounds to float in the order written). gta-reversed has no source for
// CPed::ProcessEntityCollision; it was read from the instructions at 0x5E2530.
namespace sa::pedphys {
namespace {

constexpr float kCeilingNormalZ = -0.867f;  // 0x86C32C
constexpr float kHeadNormalZ = -0.99f;      // 0x86C314
constexpr float kBoxTop = std::bit_cast<float>(0x3F733333u); // 0.95
constexpr float kNoCeiling = std::bit_cast<float>(0x47C34FFFu); // 99999.99

// CVector::Normalise (0x59C910): a zero vector becomes (1, y, z).
void Normalise(Vector3& v) {
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(squared > 0.0f)) {
        v.x = 1.0f;
        return;
    }
    const float inverse = 1.0f / std::sqrt(squared);
    v = {inverse * v.x, inverse * v.y, inverse * v.z};
}

// CrossProduct (0x59C730) with its operand order.
Vector3 Cross(const Vector3& a, const Vector3& b) {
    return {b.z * a.y - a.z * b.y, a.z * b.x - b.z * a.x, a.x * b.y - b.x * a.y};
}

void Add(Vector3& to, const Vector3& v) {
    to = {v.x + to.x, v.y + to.y, v.z + to.z};
}

}

void AdvanceScanCode(PedPhysicsWorld& world) {
    auto& code = PedPhysicsAccess::ScanCode(world);
    if (code >= 0xFFFF) {
        auto& codes = PedPhysicsAccess::ScanCodes(world);
        std::fill(codes.begin(), codes.end(), std::uint16_t{0});
        PedPhysicsAccess::ClearPedScanCodes(world);  // CWorld::ClearScanCodes clears the peds' codes too
        code = 1;
    } else {
        ++code;
    }
}

bool ScanCodeCurrent(PedPhysicsWorld& world, std::int32_t building) {
    if (IsPed(building)) {
        return world.PedScanCode(building) == PedPhysicsAccess::ScanCode(world);
    }
    auto& codes = PedPhysicsAccess::ScanCodes(world);
    const auto index = static_cast<std::size_t>(building);
    return index < codes.size() && codes[index] == PedPhysicsAccess::ScanCode(world);
}

void SetScanCode(PedPhysicsWorld& world, std::int32_t building) {
    if (IsPed(building)) {
        world.PedScanCode(building) = PedPhysicsAccess::ScanCode(world);
        return;
    }
    auto& codes = PedPhysicsAccess::ScanCodes(world);
    const auto index = static_cast<std::size_t>(building);
    if (index >= codes.size()) {
        codes.resize(index + 1, 0);
    }
    codes[index] = PedPhysicsAccess::ScanCode(world);
}

Vector3 BuildingBoundCentre(CollisionWorld& world, std::int32_t building) {
    const auto& entity = world.BuildingAt(building);
    return TransformPoint(entity.matrix, world.Model(entity.model).sphereCentre);
}

bool BuildingIsTouching(CollisionWorld& world, std::int32_t building, const Vector3& centre, float radius) {
    const Vector3 b = BuildingBoundCentre(world, building);
    const float total = world.Model(world.BuildingAt(building).model).sphereRadius + radius;
    const float dx = b.x - centre.x, dy = b.y - centre.y, dz = b.z - centre.z;
    return dz * dz + dx * dx + dy * dy < total * total;
}

bool EntityIsTouching(PedPhysicsWorld& world, std::int32_t entity, const Vector3& centre, float radius) {
    if (!IsPed(entity)) {
        return BuildingIsTouching(world.World(), entity, centre, radius);
    }
    const ColModel& col = world.PedColModel();
    const Vector3 b = TransformPoint(world.PedAt(entity)->matrix, col.sphereCentre);
    const float total = col.sphereRadius + radius;
    const float dx = b.x - centre.x, dy = b.y - centre.y, dz = b.z - centre.z;
    return dz * dz + dx * dx + dy * dy < total * total;
}

BoundRect PedBoundRect(PedPhysicsWorld& world, const PedPhysicsState& ped) {
    const ColModel& col = world.PedColModel();
    const Vector3 centre = TransformPoint(ped.matrix, col.sphereCentre);
    const float r = col.sphereRadius;
    return {centre.x - r, centre.y + r, centre.x + r, centre.y - r};
}

std::int32_t Sector(float coordinate) {
    return CollisionWorld::SectorX(coordinate);
}

void ApplyMoveSpeed(Context& c) {
    auto& ped = c.ped;
    if ((ped.physicalFlags & (PedPhysicalFlag::kDontApplySpeed | PedPhysicalFlag::kDisableMoveForce)) != 0) {
        ped.moveSpeed = {};
        return;
    }
    const float ts = c.timeStep();
    auto& p = ped.matrix.position;
    p.x = ts * ped.moveSpeed.x + p.x;
    p.y = ts * ped.moveSpeed.y + p.y;
    p.z = ts * ped.moveSpeed.z + p.z;
}

void ApplyTurnSpeed(Context& c) {
    auto& ped = c.ped;
    if ((ped.physicalFlags & PedPhysicalFlag::kDontApplySpeed) != 0) {
        ped.turnSpeed = {};
        return;
    }
    const float ts = c.timeStep();
    const Vector3 turn{ts * ped.turnSpeed.x, ts * ped.turnSpeed.y, ts * ped.turnSpeed.z};
    auto& m = ped.matrix;
    Add(m.right, Cross(turn, m.right));
    Add(m.forward, Cross(turn, m.forward));
    Add(m.up, Cross(turn, m.up));
    if ((ped.physicalFlags & (PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) == 0) {
        // The centre of mass of a ped is (0, 0, 0); negated it is (-0, -0, -0).
        const Vector3 offset = Multiply3x3(m, {-0.0f, -0.0f, -0.0f});
        Add(m.position, Cross(turn, offset));
    }
}

void ApplySpeed(Context& c) {
    ApplyMoveSpeed(c);
    ApplyTurnSpeed(c);
}

void AddCollisionRecord(Context& c, std::int32_t building) {
    auto& ped = c.ped;
    ped.physicalFlags |= PedPhysicalFlag::kOnSolidSurface;
    ped.lastCollisionTime = c.world.timeInMilliseconds;
    if ((ped.physicalFlags & PedPhysicalFlag::kCanBeCollidedWith) == 0) {
        return;
    }
    for (std::uint32_t i = 0; i < ped.numEntitiesCollided; ++i) {
        if (ped.collidedEntities[i] == building) {
            return;
        }
    }
    if (ped.numEntitiesCollided < ped.collidedEntities.size()) {
        ped.collidedEntities[ped.numEntitiesCollided++] = building;
    }
}

void SetDamagedPieceRecord(Context& c, float intensity, std::int32_t building, const ColPoint& point,
                           float distanceMult) {
    auto& ped = c.ped;
    if (intensity > ped.damageIntensity) {
        ped.damageIntensity = intensity;
        ped.pieceType = point.pieceA;
        ped.damageEntity = building;
        ped.lastCollisionPosn = point.point;
        ped.lastCollisionImpactVelocity = {distanceMult * point.normal.x, distanceMult * point.normal.y,
                                           distanceMult * point.normal.z};
        // 0x542989: an object hit with surface 0x41 on the ped's side is marked bDamaged.
        if (point.surfaceA == 0x41 && IsObject(c.world, building)) {
            c.world.Object(building).objectFlags |= 0x80000u;
        }
    }
}

bool ApplyCollisionAlt(Context& c, const ColPoint& point, float& intensity, Vector3&, Vector3&) {
    auto& ped = c.ped;
    objphys::Trace("Alt", objphys::PedBody(ped));
    // Peds have bDisableTurnForce; the general branch is never reached for them.
    const Vector3& n = point.normal;
    const float dot = ped.moveSpeed.z * n.z + ped.moveSpeed.y * n.y + ped.moveSpeed.x * n.x;
    if (!(dot < 0.0f)) {
        return false;
    }
    intensity = -(dot * ped.mass);
    // CPhysical::ApplyMoveForce (0x5429F0): speed += force * (1 / mass).
    const Vector3 force{intensity * n.x, intensity * n.y, intensity * n.z};
    if ((ped.physicalFlags & (PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) == 0) {
        const float fz = (ped.physicalFlags & PedPhysicalFlag::kDisableZ) != 0 ? 0.0f : force.z;
        const float inverse = 1.0f / ped.mass;
        ped.moveSpeed.x = force.x * inverse + ped.moveSpeed.x;
        ped.moveSpeed.y = force.y * inverse + ped.moveSpeed.y;
        ped.moveSpeed.z = fz * inverse + ped.moveSpeed.z;
    }
    return true;
}

bool ApplyFriction(Context& c, float friction, const ColPoint& point) {
    auto& ped = c.ped;
    objphys::Trace("Friction1", objphys::PedBody(ped));
    if ((ped.physicalFlags & PedPhysicalFlag::kDisableCollisionForce) != 0) {
        return false;
    }
    // bDisableTurnForce branch (0x5454DC). Values the exe keeps on the x87 stack are doubles
    // rounded to 24 bits (Round24): their exponent does not underflow; stored ones are floats.
    const Vector3& n = point.normal;
    const Vector3& v = ped.moveSpeed;
    const auto R = Round24;
    const double dot = R(R(R(double{v.z} * n.z) + R(double{v.y} * n.y)) + R(double{v.x} * n.x));
    const double dnx = R(dot * n.x);
    const float dny = static_cast<float>(R(dot * n.y));  // fstp [esp+0x2c]
    const float dnz = static_cast<float>(R(dot * n.z));  // fstp [esp+0x30]
    const double tx = R(v.x - dnx), ty = R(double{v.y} - dny), tz = R(double{v.z} - dnz);
    const double stacked = R(std::sqrt(R(R(R(tz * tz) + R(ty * ty)) + R(tx * tx))));
    const float length = static_cast<float>(stacked);  // fst [esp+0x6c]
    if (!(stacked > 0.0)) {
        return false;
    }
    const double inverse = R(1.0 / length);
    const float dirX = static_cast<float>(R(inverse * tx));  // fstp [esp+0x58]
    const double dirY = R(ty * inverse);
    const float limit = static_cast<float>(-R(R(R(double{c.timeStep()} / ped.mass) * friction)));
    double speed = -double{length};
    if (!(speed >= limit)) {
        speed = limit;
    }
    const float fx = static_cast<float>(R(dirX * speed));
    ped.frictionMoveSpeed.x = static_cast<float>(R(double{fx} + ped.frictionMoveSpeed.x));
    ped.frictionMoveSpeed.y = static_cast<float>(R(R(dirY * speed) + ped.frictionMoveSpeed.y));
    return true;
}

Vector3 ObjectSpeed(const PedPhysicsObject& object, const Matrix& matrix, const Vector3& offset) {
    Vector3 com{};
    if ((object.physicalFlags & PedPhysicalFlag::kInfiniteMass) == 0) {
        com = Multiply3x3(matrix, object.centreOfMass);  // 0x59C790
    }
    const Vector3 d{offset.x - com.x, offset.y - com.y, offset.z - com.z};
    const Vector3 turn{object.turnSpeed.x + object.frictionTurnSpeed.x, object.turnSpeed.y + object.frictionTurnSpeed.y,
                       object.turnSpeed.z + object.frictionTurnSpeed.z};
    const Vector3 cross = Cross(turn, d);
    return {object.moveSpeed.x + cross.x + object.frictionMoveSpeed.x,
            cross.y + object.moveSpeed.y + object.frictionMoveSpeed.y,
            cross.z + object.moveSpeed.z + object.frictionMoveSpeed.z};
}

PreCollision SpecialEntityPreCollisionStuff(Context& c, std::int32_t entity, bool doingShift) {
    auto& ped = c.ped;
    const objphys::Body e = objphys::PhysicalBody(c.world, entity);
    const Matrix& matrix = *e.m;
    PreCollision r;
    // 0x5E3C38: the vehicle the ped is jumping out of (bKnockedOffBike, m_pVehicle) is skipped.
    if (e.vehicle && (ped.pedFlags[1] & 0x80000000u) != 0 && ped.vehicle == entity) {
        r.collisionDisabled = true;
    } else {
        // 0x5E3C65: the entity the ped ignores (the vehicle that knocked it down,
        // CPed::KillPedWithCar) and an entity that ignores the ped (a knocked-down lamp post,
        // CObject::SpecialEntityPreCollisionStuff) are skipped. 0x5E3C7D (attached entities)
        // cannot apply: nothing is attached.
        const std::int32_t ignored = e.object    ? e.object->entityIgnoredCollision
                                     : e.vehicle ? e.vehicle->entityIgnoredCollision
                                                 : e.ped->entityIgnoredCollision;
        if (ped.entityIgnoredCollision == entity || ignored == ped.worldId) {
            r.collisionIgnored = true;
            const std::uint32_t flags = ped.pedFlags[1];
            if ((flags & 0x10u) == 0 || (flags & 0x80000000u) != 0) {
                ped.physicalFlags |= PedPhysicalFlag::kSkipLineCol;
            }
            return r;
        }
        const bool entityStuck = (*e.entityFlags & PedEntityFlag::kIsStuck) != 0;
        const bool eitherStuck = (ped.entityFlags & PedEntityFlag::kIsStuck) != 0 || entityStuck;
        const std::uint32_t flags = *e.physicalFlags;
        bool skipLine = true;
        if ((flags & PedPhysicalFlag::kDisableMoveForce) != 0) {
            if ((flags & (PedPhysicalFlag::kDisableCollisionForce | PedPhysicalFlag::kDoorHitEndStop)) != 0) {
                r.unableToMove = true;
            } else if (doingShift) {
                r.collisionDisabled = true;
            } else if (eitherStuck) {
                r.stuck = true;
            }
        } else if ((flags & (PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableZ)) != 0) {
            if (doingShift) {
                r.collisionIgnored = true;
            } else if (eitherStuck) {
                r.stuck = true;
            }
        } else if (!e.object) {
            // 0x5E3DE1 (every entity that is not an object: a vehicle or another ped): the RC
            // models (MI_RCBANDIT 0x1B9, MI_RCTIGER 0x234, MI_RCCAM 0x252) are walked through; a
            // stuck vehicle or ped cannot move. A ped's model is never one of the three.
            const std::int32_t model = e.vehicle ? e.vehicle->modelId : -1;
            if (model == 0x1B9 || model == 0x234 || model == 0x252) {
                r.collisionIgnored = true;
            } else {
                skipLine = false;
                r.unableToMove = entityStuck;
            }
        } else if ((e.object->objectFlags & PedObjectFlag::kIsLampPost) != 0 && matrix.up.z < 0.66f) {
            r.collisionIgnored = true;  // 0x5E3D18: a knocked-down lamp post
        } else if (e.object->modelId == 0x156 && matrix.position.z < ped.matrix.position.z) {
            r.collisionIgnored = true;  // 0x5E3D42: a grenade below the ped
        } else {
            const PedPhysicsObject& object = *e.object;
            skipLine = false;
            // 0x5E3D69: an object that can be uprooted, or a fixed one, standing still.
            bool still = false;
            if (object.info.uprootLimit > 0.0f || (flags & PedPhysicalFlag::kDisableCollisionForce) != 0) {
                still = std::fabs(object.moveSpeed.x) < 0.001f && std::fabs(object.moveSpeed.y) < 0.001f &&
                    std::fabs(object.moveSpeed.z) < 0.001f;
            }
            if (still || entityStuck) {
                r.unableToMove = true;
            }
        }
        if (skipLine) {
            ped.physicalFlags |= PedPhysicalFlag::kSkipLineCol;
        }
    }
    // 0x5E3E64: a climbing player skips its line test against physical entities.
    if (IsPlayer(ped) && ped.climbTaskHeight >= 0) {
        ped.physicalFlags |= PedPhysicalFlag::kSkipLineCol;
    }
    return r;
}

int ProcessEntityCollision(Context& c, std::int32_t building, std::array<ColPoint, 32>& points) {
    auto& ped = c.ped;
    auto& world = c.world;
    const bool object = IsObject(world, building);
    const bool vehicle = IsVehicle(world, building);
    objphys::Body body;
    objphys::Body* physical = nullptr;
    if (object || vehicle || IsPed(building)) {
        body = objphys::PhysicalBody(world, building);
        physical = &body;
    }
    // 0x5E269F: a boat (m_nVehicleType 5) keeps a standing ped up to 3 m above its floor.
    const bool boat = vehicle && body.vehicle->vehicleType == PedVehicleType::kBoat;
    // CEntity::IsPhysical without bCollidable: the line above the head ignores such entities.
    const bool softPhysical = physical && !physical->Has(PedPhysicalFlag::kCollidable);
    // 0x5E25C3: bTestForBlockedPositions (a gun task asked for it) with bUsesCollision collides
    // with ms_colModelPed2, whose front spheres find what blocks the arms. A player aiming an
    // arm-aimed weapon in MODE_AIMWEAPON is turned to the camera's heading for it (0x5E25D3).
    const bool blockedTest = (ped.pedFlags[2] & PedFlag::kTestForBlockedPositions) != 0 &&
                             (ped.entityFlags & PedEntityFlag::kUsesCollision) != 0;
    float savedHeading = -1001.0f; // 0x5E25BB: 0xC47A4000
    if (blockedTest && IsPlayer(ped) && ped.blockedTestHeading > -1000.0f) {
        // CPlaceable::GetHeading (0x441DB0), then CPlaceable::SetHeading (0x43E0C0).
        savedHeading = static_cast<float>(std::atan2(-static_cast<double>(ped.matrix.forward.x),
                                                     static_cast<double>(ped.matrix.forward.y)));
        SetRotateZOnly(ped.matrix, ped.blockedTestHeading);
    }
    ColModel& col = blockedTest ? world.PedColModel2() : world.PedColModel();
    auto& lines = PedPhysicsAccess::Lines(world);
    const float lineExtension = c.timeStep() * -0.15f;
    std::array<float, 2> lineTouch{1.0f, 1.0f};
    std::array<ColPoint, 2> lineContacts{};
    Vector3 slopeNormal{0.0f, 0.0f, 1.0f};
    float headTop = 0.0f;

    if ((ped.entityFlags & PedEntityFlag::kUsesCollision) == 0 &&
        (ped.physicalFlags & PedPhysicalFlag::kForceHitReturnFalse) == 0) {
        return 0;
    }
    bool lineUsed = false;
    // 0x5E26B5: no lines while shifting, with bSkipLineCol or bForceHitReturnFalse, and never
    // against another ped (0x5E26D3; an attached ped, 0x5E26C5, does not exist here).
    if ((ped.physicalFlags & 0x19000u) != 0 || IsPed(building)) {
        col.lines.clear();
        col.sphereRadius = 1.0f;
        col.boxMax.z = kBoxTop;
        col.boxMin.z = -1.0f;
    } else {
        ped.entityFlags |= PedEntityFlag::kCollisionProcessed;
        lines[0].start.z = 0.0f;
        lines[0].end.z = -1.0f;
        if ((ped.pedFlags[0] & PedFlag::kWasStanding) != 0) {
            lines[0].end.z = lineExtension + lines[0].end.z;
        }
        lineUsed = true;
        headTop = col.spheres[2].radius + col.spheres[2].centre.z;
        const bool aboveHead = (ped.pedFlags[3] & PedFlag::kCheckColAboveHead) != 0;
        if (aboveHead) {
            const float k = col.spheres[0].centre.z - col.spheres[0].radius + 1.0f;
            lines[1].start.z = headTop;
            lines[1].start.z = lines[1].start.z - k;
            lines[1].end.z = headTop;
            lines[1].end.z = k + lines[1].end.z;
            col.lines.assign(lines.begin(), lines.end());
            col.sphereRadius = lines[1].end.z;
            col.boxMax.z = lines[1].end.z;
            col.boxMin.z = lines[0].end.z;
        } else {
            col.lines.assign(lines.begin(), lines.begin() + 1);
            col.boxMax.z = kBoxTop;
            col.sphereRadius = std::fabs(lines[0].end.z);
            col.boxMin.z = lines[0].end.z;
        }
    }
    // 0x5E27CB: a stuck ped takes every contact only from buildings and objects with
    // bDisableCollisionForce.
    const bool returnAll = (ped.entityFlags & PedEntityFlag::kIsStuck) != 0 &&
        (!physical || physical->Has(PedPhysicalFlag::kDisableCollisionForce));
    // Another ped has the same CTempColModels::ms_colModelPed1 this ped has just given its lines
    // and bounds.
    const Matrix& entityMatrix = EntityMatrix(world, building);
    ColModel& other = EntityModel(world, building);
    int count = ProcessColModels(ped.matrix, col, entityMatrix, other, points, lineContacts.data(), lineTouch.data(),
                                 returnAll);
    const float startZ = ped.matrix.position.z;

    if (lineUsed) {
        col.lines.clear();
        col.sphereRadius = 1.0f;
        col.boxMin.z = -1.0f;
        col.boxMax.z = kBoxTop;
        const ColPoint& ground = lineContacts[0];
        if (lineTouch[0] < 1.0f) {
            const bool standing = (ped.pedFlags[0] & PedFlag::kIsStanding) != 0;
            // A building already gave a higher floor this check: only the landing below runs
            // (0x5E2892; on a boat the floor may be up to 3 m below, 0x5E28B7).
            if (!standing || ground.point.z + 1.0f > startZ || (boat && ground.point.z + 3.0f > startZ)) {
                bool ceilingHit = false;
                for (int i = 0; i < count; ++i) {
                    if (points[static_cast<std::size_t>(i)].normal.z < kCeilingNormalZ) {
                        ceilingHit = true;
                    }
                }
                // 0x5E299A: the ground line's surface lighting, eased in for players.
                ped.contactSurfaceBrightness = PedContactSurfaceBrightness(ped.contactSurfaceBrightness,
                    ground.lightingB, world.dnBalance, c.timeStep(), IsPlayer(ped));
                if (!standing && (object || vehicle)) {
                    // 0x5E2A6B: the first floor of this check is a vehicle or an object (not a
                    // ped): the ped stands on it; a boat sets bOnBoat, and a vehicle gives the ped
                    // its contact surface brightness (0x5E2B22).
                    const Vector3& at = entityMatrix.position;
                    ped.standingOnEntity = building;
                    ped.standingOnOffset = {ground.point.x - at.x, ground.point.y - at.y, ground.point.z - at.z};
                    ped.contactEntity = building;
                    if (boat) {
                        ped.pedFlags[1] |= PedFlag::kOnBoat;
                    } else {
                        ped.pedFlags[1] &= ~PedFlag::kOnBoat;
                    }
                    if (vehicle) {
                        ped.contactSurfaceBrightness = body.vehicle->contactSurfaceBrightness;
                    }
                } else {
                    ped.contactEntity = building;
                    ped.pedFlags[1] &= 0xFFFFFF7Du;
                }
                if ((ped.pedFlags[3] & PedFlag::kCheckColAboveHead) != 0 && lineTouch[1] < 1.0f &&
                    lineContacts[1].point.z < ped.ceilingZ && !softPhysical) {
                    ped.ceilingZ = lineContacts[1].point.z;
                }
                const bool headStuck = (ped.pedFlags[1] & PedFlag::kHeadStuckInCollision) != 0;
                bool blocked = ceilingHit;
                if (headStuck && !(ground.point.z + 1.0f < ped.matrix.position.z)) {
                    // 0x5E2BC1: only a building floor lets a stuck head rise when moving up.
                    if (physical) {
                        blocked = true;
                    } else {
                        const float dot = ground.normal.y * ped.moveSpeed.y + ground.normal.z * ped.moveSpeed.z +
                            ground.normal.x * ped.moveSpeed.x;
                        if (!(dot > 0.0f)) {
                            blocked = true;
                        }
                    }
                }
                if (!blocked) {
                    float z;
                    // 0x5E2C04: against 99999.99 (0x86C328), the value with no ceiling found.
                    if (ped.ceilingZ < kNoCeiling) {
                        z = ground.point.z + 1.0f;
                        if (!(ground.point.z + headTop + 1.0f <= ped.ceilingZ)) {
                            const float limit = ped.ceilingZ - headTop;
                            slopeNormal = ground.normal;
                            if (!(limit >= z)) {
                                z = limit;
                            }
                        }
                    } else {
                        z = ground.point.z + 1.0f;
                        ped.pedFlags[1] &= ~PedFlag::kHeadStuckInCollision;
                    }
                    ped.matrix.position.z = z;
                } else if (headStuck && !vehicle) {
                    // 0x5E2CA3: not against a vehicle's floor.
                    slopeNormal = ground.normal;
                }
                ped.groundNormal = ground.normal;
                ped.contactSurface = ground.surfaceB;
                if (world.Surfaces().IsSteepSlope(ground.surfaceB)) {
                    ped.pedFlags[1] |= PedFlag::kHitSteepSlope;
                }
            }
            // 0x5E2D06..0x5E3094: the landing damage events.
            LandingDamage(c, building, physical ? physical->move : nullptr, ground.surfaceB);
            ped.pedFlags[0] |= PedFlag::kIsStanding;
            ped.moveSpeed.z = 0.0f;
            if (startZ + 0.1f < ped.matrix.position.z && IsPlayer(ped)) {
                // Stepped up: the spheres are tested again at the new height.
                count = ProcessColModels(ped.matrix, col, entityMatrix, other, points, nullptr, nullptr, false);
            }
        } else {
            if ((ped.pedFlags[3] & PedFlag::kCheckColAboveHead) != 0 && lineTouch[1] < 1.0f &&
                lineContacts[1].point.z < ped.ceilingZ && !softPhysical) {
                ped.ceilingZ = lineContacts[1].point.z;
                if ((ped.pedFlags[0] & PedFlag::kIsStanding) != 0 &&
                    !(headTop + ped.matrix.position.z <= lineContacts[1].point.z)) {
                    ped.matrix.position.z = lineContacts[1].point.z - headTop;
                }
            }
            ped.pedFlags[1] &= ~PedFlag::kOnBoat;
        }
    }

    // 0x5E31F1: with bTestForBlockedPositions the contacts of ms_colModelPed2's front spheres
    // (piece > 2) set the blocked flags and leave the list: they do not push the ped. Another
    // ped blocks no midriff; a fallen one blocks nothing, a ducking one no arm (0x5E322D).
    for (int i = 0; i < count;) {
        if ((ped.pedFlags[2] & PedFlag::kTestForBlockedPositions) == 0 ||
            (ped.entityFlags & PedEntityFlag::kUsesCollision) == 0 || points[static_cast<std::size_t>(i)].pieceA <= 2) {
            ++i;
            continue;
        }
        bool anyBlock = true, armBlock = true, midriffBlock = true;
        if (IsPed(building)) {
            midriffBlock = false;
            const PedPhysicsState& otherPed = *world.PedAt(building);
            if ((otherPed.pedFlags[2] & PedFlag::kFallenDown) != 0) {
                anyBlock = false;
            } else if ((otherPed.pedFlags[0] & PedFlag::kIsDucking) != 0) {
                armBlock = false;
            }
        }
        const std::uint8_t piece = points[static_cast<std::size_t>(i)].pieceA;
        if (piece == 6 && anyBlock && armBlock) {
            ped.pedFlags[2] |= PedFlag::kRightArmBlocked;
        } else if (piece == 5 && anyBlock && armBlock) {
            ped.pedFlags[2] |= PedFlag::kLeftArmBlocked;
        } else if (piece == 8 && anyBlock) {
            ped.pedFlags[2] |= PedFlag::kDuckRightArmBlocked;
        } else if (piece == 4 && midriffBlock) {
            ped.pedFlags[2] |= PedFlag::kMidriffBlockedForJump;
        }
        // 0x5E32AF: the later points move down one place (CColPoint::operator=).
        for (int j = i; j < count - 1; ++j) {
            points[static_cast<std::size_t>(j)] = points[static_cast<std::size_t>(j + 1)];
        }
        --count;
    }

    // 0x5E330B: a train with bDisableCollisionForce does not push down: downward normals are
    // flattened. Trains are not ported, so this never runs here.
    if (vehicle && body.vehicle->vehicleSubType == PedVehicleType::kTrain &&
        physical->Has(PedPhysicalFlag::kDisableCollisionForce)) {
        for (int i = 0; i < count; ++i) {
            ColPoint& point = points[static_cast<std::size_t>(i)];
            if (point.normal.z < 0.0f) {
                point.normal.z = 0.0f;
                Normalise(point.normal);
            }
        }
    }

    // 0x5E3366: the heading back (CMatrix::SetRotateZOnly).
    if (savedHeading > -1000.0f) {
        SetRotateZOnly(ped.matrix, savedHeading);
    }

    // 0x5E3391: against static geometry (buildings and static objects), after standing,
    // wall normals are flattened.
    const bool staticEntity = !physical || physical->Static();
    if (staticEntity && (ped.pedFlags[0] & PedFlag::kWasStanding) != 0 && count > 0) {
        for (int i = 0; i < count; ++i) {
            ColPoint& point = points[static_cast<std::size_t>(i)];
            Vector3 n = point.normal;
            if (n.z < kHeadNormalZ && point.pieceA == 2 && IsPlayer(ped)) {
                const float vx = ped.moveSpeed.x, vy = ped.moveSpeed.y;
                float length = std::sqrt(vx * vx + vy * vy);
                if (!(length >= 0.001f)) {
                    length = 0.001f;
                }
                const float k = -1.0f / length;
                n.x = k * vx;
                n.y = k * vy;
                ped.matrix.position.z = ped.matrix.position.z - 0.05f;
                ped.pedFlags[1] |= PedFlag::kHeadStuckInCollision | PedFlag::kHitSteepSlope;
            } else {
                const float length = std::sqrt(n.y * n.y + n.x * n.x);
                if (length != 0.0f) {
                    const float inverse = 1.0f / length;
                    n.x = n.x * inverse;
                    n.y = n.y * inverse;
                }
            }
            Normalise(n);
            point.normal = n;
            if (world.Surfaces().IsSteepSlope(point.surfaceB)) {
                ped.pedFlags[1] |= PedFlag::kHitSteepSlope;
            }
        }
    }

    // 0x5E34F6: a sloped floor under a low ceiling pushes the ped sideways. The point keeps
    // the surfaces and depth left in the array.
    if (slopeNormal.z < 1.0f) {
        ColPoint& point = points[static_cast<std::size_t>(count)];
        point.normal = {slopeNormal.x, slopeNormal.y, 0.0f};
        Normalise(point.normal);
        const float sx = point.normal.x * 0.35f, sy = point.normal.y * 0.35f, sz = point.normal.z * 0.35f;
        point.point = {ped.matrix.position.x - sx, ped.matrix.position.y - sy, ped.matrix.position.z - sz};
        ++count;
        ped.pedFlags[1] |= PedFlag::kHitSteepSlope;
    }

    if (count > 0 || lineTouch[0] < 1.0f) {
        AddCollisionRecord(c, building);
        if (physical) {
            objphys::AddCollisionRecord(world, *physical, ped.worldId);
        }
        if (count > 0 && staticEntity) {
            ped.entityFlags |= PedEntityFlag::kHasHitWall;
        }
    }
    return count;
}

}
