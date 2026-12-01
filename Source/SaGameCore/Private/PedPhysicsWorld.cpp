#include "ObjectPhysicsInternal.h"
#include "ObjectDamage.h"

#include <bit>

// Ported from the gta_sa.exe 1.0 US disassembly (x87 at single precision). The world here
// holds buildings, objects, vehicles and the peds of the ped lists (PedPhysicsWorld::AddPed).
namespace sa::pedphys {

// The building-side checks that ProcessCollisionSectorList (0x54BC0F) and
// ProcessShiftSectorList (0x546844) share. DoesNotCollideWithFlyers (0x532D40, a model flag)
// is reached only with the ped's bDontCollideWithFlyers, which walking peds never have.
bool BuildingCollisionDisabled(const PedPhysicsState& ped) {
    if ((ped.physicalFlags & PedPhysicalFlag::kDisableCollisionForce) != 0) {
        return true;
    }
    return (ped.physicalFlags & PedPhysicalFlag::kDisableZ) != 0 &&
        (ped.physicalFlags & PedPhysicalFlag::kApplyGravity) == 0;
}

namespace {

constexpr std::uint32_t kStatusSimple = 2;

// CPed::SpecialEntityCalcCollisionSteps (0x5E3E90) for a ped that is not attached.
std::uint8_t CalcCollisionSteps(PedPhysicsState& ped, float timeStep) {
    const Vector3& v = ped.moveSpeed;
    const float squared = v.x * v.x + v.y * v.y + v.z * v.z;
    const bool player = IsPlayer(ped);
    if (!player && squared * timeStep * timeStep < 0.09f) {
        return 1;
    }
    const float speed = std::sqrt(squared) * timeStep;
    int steps;
    if (player) {
        // 0x5E3F21: a player standing on an object uses 6.666667 and at least 4 steps.
        const bool onObject = ped.standingOnEntity >= 0;
        const float scaled = speed * std::bit_cast<float>(onObject ? 0x40D55555u : 0x40555555u);
        const double rounded = std::ceil(static_cast<double>(scaled));
        const double least = onObject ? 4.0 : 2.0;
        steps = rounded < least ? static_cast<int>(least) : static_cast<int>(rounded);
    } else {
        steps = static_cast<int>(std::ceil(static_cast<double>(speed * 5.0f)));
        ped.elasticity = ped.elasticity + ped.elasticity;
    }
    return static_cast<std::uint8_t>(steps);
}

float MovedDistance(const Vector3& now, const Vector3& before) {
    return Magnitude({now.x - before.x, now.y - before.y, now.z - before.z});
}

void SetSafe(PedPhysicsState& ped) {
    ped.entityFlags = (ped.entityFlags & ~PedEntityFlag::kIsStuck) | PedEntityFlag::kIsInSafePosition;
}

bool Safe(const PedPhysicsState& ped) {
    return (ped.entityFlags & PedEntityFlag::kIsInSafePosition) != 0;
}

template <typename Visit>
bool ForEachSector(const BoundRect& rect, Visit visit) {
    for (std::int32_t y = Sector(rect.bottom); y <= Sector(rect.top); ++y) {
        for (std::int32_t x = Sector(rect.left); x <= Sector(rect.right); ++x) {
            if (visit(x, y)) {
                return true;
            }
        }
    }
    return false;
}

}

namespace {

// The ApplyCollisionAlt response of one entity's contacts (the branch for buildings,
// objects with bCollidable and objects unable to move), 0x54C94B..0x54CEFA.
bool OneBodyResponse(Context& c, std::int32_t entity, const PreCollision& pre, bool& result) {
    auto& ped = c.ped;
    auto& world = c.world;
    float& intensity = c.thisIntensity;
    SetScanCode(world, entity);
    const int count = ProcessEntityCollision(c, entity, world.colPoints);
    if (count <= 0) {
        return false;
    }
    std::uint8_t accepted = 0;
    float maxIntensity = 0.0f;
    Vector3 outMove{}, outTurn{};
    const bool contacted = (ped.entityFlags & PedEntityFlag::kHasContacted) != 0;
    for (int i = 0; i < count; ++i) {
        const ColPoint& point = world.colPoints[static_cast<std::size_t>(i)];
        if (pre.stuck || (point.pieceA >= 13 && point.pieceA <= 16)) {
            // CPhysical::ApplySoftCollision (0x543890): a stuck ped against an infinite-mass
            // or disable-Z object with bCollidable (ObjectPhysicsCollision.cpp).
            objphys::Body body = objphys::PedBody(ped);
            const bool soft = objphys::ApplySoftCollisionOne(world, body, point, intensity);
            if (!contacted && soft && !(point.surfaceA == 0x3C && point.surfaceB == 0x3C)) {
                const float friction = world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB);
                if (ApplyFriction(c, friction, point)) {
                    ped.entityFlags |= PedEntityFlag::kHasContacted;
                }
            }
            continue;
        }
        if (!ApplyCollisionAlt(c, point, intensity, outMove, outTurn)) {
            continue;
        }
        ++accepted;
        if (intensity > maxIntensity) {
            maxIntensity = intensity;
        }
        if (contacted) {
            SetDamagedPieceRecord(c, intensity, entity, point, 1.0f);
            continue;
        }
        float friction = world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB) /
            static_cast<float>(count);
        friction = 150.0f * friction * intensity;
        SetDamagedPieceRecord(c, intensity, entity, point, 1.0f);
        if (ApplyFriction(c, friction, point)) {
            ped.entityFlags |= PedEntityFlag::kHasContacted;
        }
    }
    if (accepted == 0) {
        return false;
    }
    const float inverse = 1.0f / static_cast<float>(accepted);
    ped.moveSpeed.x = outMove.x * inverse + ped.moveSpeed.x;
    ped.moveSpeed.y = outMove.y * inverse + ped.moveSpeed.y;
    ped.moveSpeed.z = outMove.z * inverse + ped.moveSpeed.z;
    ped.turnSpeed.x = outTurn.x * inverse + ped.turnSpeed.x;
    ped.turnSpeed.y = outTurn.y * inverse + ped.turnSpeed.y;
    ped.turnSpeed.z = outTurn.z * inverse + ped.turnSpeed.z;
    if (IsObject(world, entity)) {
        const PedPhysicsObject& object = world.Object(entity);
        if (object.colDamageEffect != 0 && maxIntensity > 20.0f) {
            // 0x54CEE0: CObject::ObjectDamage(intensity, &colPoints[0].point,
            // &CPhysical::fxDirection (colPoints[0].normal), ped, WEAPON_UNIDENTIFIED).
            ReportObjectDamage(world, {entity, maxIntensity, world.colPoints[0].point,
                                       world.colPoints[0].normal, 0x37, ped.worldId});
        }
    }
    if (!world.secondShift) {
        return true;
    }
    result = true;
    return false;
}

}

bool ProcessCollisionSectorList(Context& c, std::int32_t sectorX, std::int32_t sectorY) {
    auto& ped = c.ped;
    auto& world = c.world;
    auto& collision = world.World();
    const ColModel& col = world.PedColModel();
    const float radius = col.sphereRadius;
    const Vector3 centre = TransformPoint(ped.matrix, col.sphereCentre);
    bool result = false;
    c.thisIntensity = -1.0f;   // 0x54BACA
    c.entityIntensity = -1.0f;
    // The lists in the exe's order (jump table 0x54CFE0): buildings, vehicles, objects, peds.
    // A response may put an entity at the head of a list (CPhysical::RemoveAndAdd of a ped taken
    // out of its safe position does not: UnsetIsInSafePosition only moves it), so the lists are
    // walked as they stand.
    const std::vector<std::int32_t>* lists[] = {&collision.SectorBuildings(sectorX, sectorY),
                                                &collision.RepeatSectorVehicles(sectorX, sectorY),
                                                &collision.RepeatSectorObjects(sectorX, sectorY),
                                                &world.RepeatSectorPeds(sectorX, sectorY)};
    for (const auto* list : lists) {
        for (auto it = list->rbegin(); it != list->rend(); ++it) {
            const std::int32_t entity = *it;
            // 0x54BB96: bUsesCollision, the entity itself, the scan code.
            if (!EntityUsesCollision(world, entity) || entity == ped.worldId || ScanCodeCurrent(world, entity)) {
                continue;
            }
            if (!EntityIsTouching(world, entity, centre, radius)) {
                // 0x54CF54: out of reach the ped stops ignoring the entity, and a physical entity
                // stops ignoring the ped.
                if (ped.entityIgnoredCollision == entity) {
                    ped.entityIgnoredCollision = -1;
                }
                if (IsObject(world, entity) && world.Object(entity).entityIgnoredCollision == ped.worldId) {
                    world.Object(entity).entityIgnoredCollision = -1;
                } else if (IsVehicle(world, entity) && world.Vehicle(entity).entityIgnoredCollision == ped.worldId) {
                    world.Vehicle(entity).entityIgnoredCollision = -1;
                } else if (IsPed(entity) && world.PedAt(entity)->entityIgnoredCollision == ped.worldId) {
                    world.PedAt(entity)->entityIgnoredCollision = -1;
                }
                continue;
            }
            ped.physicalFlags &= ~PedPhysicalFlag::kSkipLineCol;
            const bool physical = IsPhysical(world, entity);
            PreCollision pre;
            if (!physical) {
                pre.stuck = (ped.physicalFlags & PedPhysicalFlag::kInfiniteMass) != 0 &&
                    (ped.entityFlags & PedEntityFlag::kIsStuck) != 0;
                pre.collisionDisabled = BuildingCollisionDisabled(ped);
            } else {
                pre = SpecialEntityPreCollisionStuff(c, entity, false);
            }
            if ((ped.entityFlags & PedEntityFlag::kUsesCollision) == 0 || pre.collisionIgnored ||
                pre.collisionDisabled) {
                SetScanCode(world, entity);
                if (!pre.collisionDisabled) {
                    const int count = ProcessEntityCollision(c, entity, world.colPoints);
                    if ((ped.physicalFlags & PedPhysicalFlag::kForceHitReturnFalse) != 0 && !pre.collisionIgnored &&
                        count > 0) {
                        return true;
                    }
                    // 0x54CF36: the player (FindPlayerPed(), taken as any player ped here) stops
                    // ignoring an entity its collision model no longer touches.
                    if (count == 0 && ped.entityIgnoredCollision == entity && IsPlayer(ped)) {
                        ped.entityIgnoredCollision = -1;
                    }
                }
                continue;
            }
            if (!physical || objphys::PhysicalBody(world, entity).Has(PedPhysicalFlag::kCollidable) || pre.unableToMove) {
                if (OneBodyResponse(c, entity, pre, result)) {
                    return true;
                }
                continue;
            }
            if (TwoBodyResponse(c, entity, pre, result)) {
                return true;
            }
        }
    }
    return result;
}

bool CheckCollision(Context& c) {
    auto& ped = c.ped;
    ped.entityFlags &= ~PedEntityFlag::kCollisionProcessed;
    if ((ped.physicalFlags & 0x19000u) == 0) {
        ped.standingOnEntity = -1;  // 0x54D955
        if ((ped.pedFlags[0] & PedFlag::kIsStanding) != 0) {
            ped.pedFlags[0] = (ped.pedFlags[0] & ~PedFlag::kIsStanding) | PedFlag::kWasStanding;
        }
    }
    // 0x54D977: a climbing player hanging, pulling up or at the edge skips its line test.
    const std::int8_t climb = ped.climbTaskHeight;
    if (IsPlayer(ped) && (climb == 1 || climb == 2 || climb == 3 || climb == 5)) {
        ped.physicalFlags |= PedPhysicalFlag::kSkipLineCol;
    }
    AdvanceScanCode(c.world);
    return ForEachSector(PedBoundRect(c.world, ped),
                         [&](std::int32_t x, std::int32_t y) { return ProcessCollisionSectorList(c, x, y); });
}

bool ProcessShiftSectorList(Context& c, std::int32_t sectorX, std::int32_t sectorY) {
    auto& ped = c.ped;
    auto& world = c.world;
    auto& collision = world.World();
    const ColModel& col = world.PedColModel();
    const float radius = col.sphereRadius;
    float maxDepth = 0.0f;
    Vector3 shift{};
    std::uint32_t accepted = 0;
    const Vector3 centre = TransformPoint(ped.matrix, col.sphereCentre);
    // The lists in the exe's order (jump table 0x546CF0): objects, peds, vehicles, buildings.
    const std::vector<std::int32_t>* lists[] = {&collision.RepeatSectorObjects(sectorX, sectorY),
                                                &world.RepeatSectorPeds(sectorX, sectorY),
                                                &collision.RepeatSectorVehicles(sectorX, sectorY),
                                                &collision.SectorBuildings(sectorX, sectorY)};
    for (const auto* list : lists) {
        for (auto it = list->rbegin(); it != list->rend(); ++it) {
            const std::int32_t entity = *it;
            const bool object = IsObject(world, entity);
            const bool physical = object || IsVehicle(world, entity) || IsPed(entity);
            // 0x5467A2: after hitting a wall only buildings, fixed objects and static objects
            // that have not exploded are shifted against (no vehicles, no peds).
            bool afterWall = !physical;
            if (object) {
                const PedPhysicsObject& o = world.Object(entity);
                afterWall = (o.physicalFlags & PedPhysicalFlag::kDisableCollisionForce) != 0 ||
                    ((o.entityFlags & (PedEntityFlag::kIsStatic | PedEntityFlag::kIsStaticWaitingForCollision)) != 0 &&
                     (o.objectFlags & PedObjectFlag::kIsExploded) == 0);
            }
            // 0x5467E0: the entity itself, the scan code, bUsesCollision.
            if (entity == ped.worldId || ScanCodeCurrent(world, entity) || !EntityUsesCollision(world, entity)) {
                continue;
            }
            if ((ped.entityFlags & PedEntityFlag::kHasHitWall) != 0 && !afterWall) {
                continue;
            }
            if (!EntityIsTouching(world, entity, centre, radius)) {
                continue;
            }
            PreCollision pre;
            if (!physical) {
                pre.collisionDisabled = BuildingCollisionDisabled(ped);
            } else {
                pre = SpecialEntityPreCollisionStuff(c, entity, true);
            }
            ped.physicalFlags |= PedPhysicalFlag::kSkipLineCol;
            if (pre.collisionIgnored || pre.collisionDisabled) {
                continue;
            }
            SetScanCode(world, entity);
            const int count = ProcessEntityCollision(c, entity, world.shiftColPoints);
            // 0x5469C7: a door does not push the ped up or down.
            const bool door = object &&
                (world.Object(entity).physicalFlags & PedPhysicalFlag::kDisableMoveForce) != 0;
            for (int i = 0; i < count; ++i) {
                const ColPoint& point = world.shiftColPoints[static_cast<std::size_t>(i)];
                if (!(point.depth > 0.0f) || (point.pieceB >= 13 && point.pieceB <= 16)) {
                    continue;
                }
                ++accepted;
                if (door && !(std::fabs(point.normal.z) <= 0.1f)) {
                    continue;
                }
                shift = {shift.x + point.normal.x, shift.y + point.normal.y, shift.z + point.normal.z};
                if (point.depth > maxDepth) {
                    maxDepth = point.depth;
                }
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
        // A ped moves by 1.5 * depth, clamped to 0.005 .. 0.3 (0x546B12).
        const float scaled = 1.5f * maxDepth;
        float scale;
        if (0.005f > scaled) {
            scale = 0.005f;
        } else {
            scale = 0.3f >= scaled ? scaled : 0.3f;
        }
        delta = {scale * shift.x, shift.y * scale, scale * shift.z};
    }
    auto& p = ped.matrix.position;
    p = {delta.x + p.x, delta.y + p.y, delta.z + p.z};
    return true;
}

}

namespace sa {

using namespace pedphys;

void PedPhysicsWorld::ProcessCollision(PedPhysicsState& ped) {
    Context c{*this, ped};
    objphys::Trace("ProcessCollision", objphys::PedBody(ped));
    ped.movingSpeed = 0.0f;
    ped.physicalFlags &= 0xFFFF6FFFu; // processing shift, skip line collision
    if ((ped.entityFlags & PedEntityFlag::kUsesCollision) == 0 ||
        (ped.physicalFlags & PedPhysicalFlag::kDisableSimpleCollision) != 0) {
        SetSafe(ped);
        PedRemoveAndAdd(ped);
        return;
    }
    const float oldTimeStep = timeStep;
    const float oldElasticity = ped.elasticity;
    Matrix oldMatrix = ped.matrix;
    const std::uint8_t steps = CalcCollisionSteps(ped, timeStep);
    const float step = oldTimeStep / static_cast<float>(steps);
    const float minimum = std::bit_cast<float>(0x3727C5ACu); // 1e-5
    for (std::uint32_t i = 1; i < steps; ++i) {
        const float partial = static_cast<float>(i) * step;
        timeStep = partial > minimum ? partial : minimum;
        ApplySpeed(c);
        const bool hit = CheckCollision(c);
        if (ped.moveSpeed.z == 0.0f && (ped.pedFlags[0] & PedFlag::kWasStanding) == 0 &&
            (ped.pedFlags[0] & PedFlag::kIsStanding) != 0) {
            oldMatrix.position.z = ped.matrix.position.z;
        }
        ped.matrix = oldMatrix;
        timeStep = oldTimeStep > minimum ? oldTimeStep : minimum;
        if (hit) {
            ped.elasticity = oldElasticity;
            return;
        }
    }
    ApplySpeed(c);
    Reorthogonalise(ped.matrix);
    ped.physicalFlags &= 0xFFFF6FFFu;
    const bool moving = ped.moveSpeed.x != 0.0f || ped.moveSpeed.y != 0.0f || ped.moveSpeed.z != 0.0f ||
        ped.turnSpeed.x != 0.0f || ped.turnSpeed.y != 0.0f || ped.turnSpeed.z != 0.0f;
    if (moving || (ped.physicalFlags & PedPhysicalFlag::kProcessCollisionEvenIfStationary) != 0 ||
        ped.status == 0 || IsPlayer(ped) || (ped.pedFlags[2] & PedFlag::kTestForBlockedPositions) != 0 ||
        (ped.pedFlags[0] & PedFlag::kIsStanding) == 0) {
        if (CheckCollision(c)) {
            ped.matrix = oldMatrix;
            ped.elasticity = oldElasticity;
            return;
        }
    } else {
        ped.pedFlags[0] |= PedFlag::kIsStanding;
    }
    SetSafe(ped);
    ped.physicalFlags &= ~(PedPhysicalFlag::kProcessCollisionEvenIfStationary | PedPhysicalFlag::kSkipLineCol);
    ped.elasticity = oldElasticity;
    ped.movingSpeed = MovedDistance(ped.matrix.position, oldMatrix.position);
    PedRemoveAndAdd(ped);
}

void PedPhysicsWorld::ProcessShift(PedPhysicsState& ped) {
    Context c{*this, ped};
    objphys::Trace("ProcessShift", objphys::PedBody(ped));
    const BoundRect rect = PedBoundRect(*this, ped);
    ped.movingSpeed = 0.0f;
    if (ped.status == kStatusSimple || (ped.physicalFlags & 0xE0u) != 0) {
        if ((ped.physicalFlags & 0xE0u) != 0) {
            ped.turnSpeed = {};
        }
        SetSafe(ped);
        PedRemoveAndAdd(ped);
        return;
    }
    bool damp = (ped.entityFlags & PedEntityFlag::kHasHitWall) != 0;
    if (damp && ped.standingOnEntity >= 0) {
        // 0x54DB74: a ped on an entity with bDisableCollisionForce and no bCollidable is damped
        // only in the second shift; otherwise always (gta-reversed differs).
        const std::uint32_t flags = *objphys::PhysicalBody(*this, ped.standingOnEntity).physicalFlags;
        if ((flags & PedPhysicalFlag::kDisableCollisionForce) != 0 && (flags & PedPhysicalFlag::kCollidable) == 0) {
            damp = secondShift;
        }
    }
    if (damp) {
        const float move = Pow(0.707f, timeStep);
        ped.moveSpeed = {ped.moveSpeed.x * move, ped.moveSpeed.y * move, ped.moveSpeed.z * move};
        const float turn = Pow(0.707f, timeStep);
        ped.turnSpeed = {ped.turnSpeed.x * turn, ped.turnSpeed.y * turn, ped.turnSpeed.z * turn};
    }
    const Matrix oldMatrix = ped.matrix;
    ApplySpeed(c);
    Reorthogonalise(ped.matrix);
    AdvanceScanCode(*this);
    bool shifted = false;
    for (std::int32_t y = Sector(rect.bottom); y <= Sector(rect.top); ++y) {
        for (std::int32_t x = Sector(rect.left); x <= Sector(rect.right); ++x) {
            if (ProcessShiftSectorList(c, x, y)) {
                shifted = true;
            }
        }
    }
    ped.physicalFlags &= ~PedPhysicalFlag::kProcessingShift;
    if (shifted) {
        AdvanceScanCode(*this);
        bool hit = false;
        for (std::int32_t y = Sector(rect.bottom); y <= Sector(rect.top); ++y) {
            for (std::int32_t x = Sector(rect.left); x <= Sector(rect.right); ++x) {
                if (ProcessCollisionSectorList(c, x, y)) {
                    if (!secondShift) {
                        ped.matrix = oldMatrix;
                        return;
                    }
                    hit = true;
                }
            }
        }
        if (hit) {
            ped.matrix = oldMatrix;
            return;
        }
    }
    SetSafe(ped);
    ped.movingSpeed = MovedDistance(ped.matrix.position, oldMatrix.position);
    PedRemoveAndAdd(ped);
}

void PedPhysicsWorld::ProcessFrame(PedPhysicsState& ped, const PedPhysicsFrameInput& input) {
    ProcessFrame(ped, input, {});
}

void PedPhysicsWorld::ProcessFrame(PedPhysicsState& ped, const PedPhysicsFrameInput& input,
                                   const PedIntelligenceHook& intelligence) {
    ProcessControl(ped, input, intelligence);
    if ((ped.entityFlags & PedEntityFlag::kWasPostponed) != 0) {
        // CWorld::Process (0x568667): postponed entities run again with bForceProcessControl.
        forceProcessControl = true;
        ProcessControl(ped, input, intelligence);
        forceProcessControl = false;
    }
    ProcessCollisionPasses(ped);
}

void PedPhysicsWorld::ProcessCollisionPasses(PedPhysicsState& ped) {
    ProcessCollisionPasses(std::vector<PedPhysicsState*>{&ped});
}

void PedPhysicsWorld::ProcessCollisionPasses(const std::vector<PedPhysicsState*>& peds) {
    // CWorld::Process (0x568743..0x5689CF): collision passes, then two shift passes, each over
    // the whole list.
    noMoreCollisionTorque = false;
    for (PedPhysicsState* ped : peds) {
        if (!Safe(*ped)) {
            ProcessCollision(*ped);
        }
    }
    noMoreCollisionTorque = true;
    for (int pass = 0; pass < 4; ++pass) {
        for (PedPhysicsState* ped : peds) {
            if (!Safe(*ped)) {
                ProcessCollision(*ped);
            }
        }
    }
    for (PedPhysicsState* ped : peds) {
        if (!Safe(*ped)) {
            ped->entityFlags |= PedEntityFlag::kIsStuck;
            ProcessCollision(*ped);
            if (!Safe(*ped)) {
                ped->entityFlags |= PedEntityFlag::kIsStuck;
            }
        }
    }
    secondShift = false;
    for (PedPhysicsState* ped : peds) {
        if (!Safe(*ped)) {
            ProcessShift(*ped);
            if (!Safe(*ped)) {
                ped->entityFlags |= PedEntityFlag::kIsStuck;
            }
        }
    }
    secondShift = true;
    for (PedPhysicsState* ped : peds) {
        if (!Safe(*ped)) {
            ProcessShift(*ped);
            if (!Safe(*ped)) {
                ped->entityFlags |= PedEntityFlag::kIsStuck;
                if (ped->status == 0) {
                    const double damp = PowDouble(0.707f, timeStep);
                    ped->moveSpeed = {MulPow(damp, ped->moveSpeed.x), MulPow(damp, ped->moveSpeed.y),
                                      MulPow(damp, ped->moveSpeed.z)};
                    Context c{*this, *ped};
                    ApplyMoveSpeed(c);
                    ApplyTurnSpeed(c);
                }
            }
        }
    }
}

}
