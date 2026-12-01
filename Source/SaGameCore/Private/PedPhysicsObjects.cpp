#include "ObjectPhysicsInternal.h"

#include <bit>
#include <cmath>

// The walking ped against CObjects and vehicles that can move, from the gta_sa.exe 1.0 US
// disassembly (x87 at single precision: every operation rounds to float in the order written):
// the ped's side of each call with the object, vehicle or other ped as the other body. The object's own CObject::ProcessControl,
// ProcessCollision and ProcessShift live in ObjectPhysics*.cpp and run in
// PedPhysicsWorld::ProcessWorldFrame (docs/notes/objects-move.ru.md).
namespace sa {

PedPhysicsObject MakePedPhysicsObject(std::int32_t modelId, const PedObjectInfo* info, const ColModel& model,
                                      bool swaysInWind, bool lampPost) {
    // CPhysical::CPhysical: mass and turn mass 1, air resistance 0.1, bApplyGravity,
    // bUsesCollision. CObject::Init (0x59F840): static, OBJECT_GAME, bCanBeAttachedToMagnet.
    PedPhysicsObject object;
    object.modelId = modelId;
    object.objectFlags = 0x40000;
    // CObjectData::SetObjectData (0x5A2D00).
    if (!info) {
        object.mass = std::bit_cast<float>(0x47C34F80u); // 99999
        object.turnMass = object.mass;
        object.physicalFlags = (object.physicalFlags & ~PedPhysicalFlag::kApplyGravity) |
            PedPhysicalFlag::kDisableCollisionForce | PedPhysicalFlag::kCollidable | PedPhysicalFlag::kExplosionProof;
        object.info = PedObjectInfo{};
    } else {
        object.info = *info;
        object.mass = info->mass;
        object.turnMass = info->turnMass;
        object.airResistance = info->airResistance;
        object.elasticity = info->elasticity;
        object.buoyancy = info->buoyancy;
        object.colDamageEffect = info->colDamageEffect;
        if (!(info->mass < 99998.0f)) {
            object.physicalFlags = (object.physicalFlags & ~PedPhysicalFlag::kApplyGravity) |
                PedPhysicalFlag::kDisableCollisionForce | PedPhysicalFlag::kCollidable;
            if (info->colDamageEffect == 0) {
                object.physicalFlags |= PedPhysicalFlag::kExplosionProof;
            }
        }
        switch (info->specialColResponseCase) {
        case 6: // SWINGDOOR
            object.physicalFlags |= PedPhysicalFlag::kDisableMoveForce;
            object.objectFlags &= ~(PedObjectFlag::kIsDoorMoving | PedObjectFlag::kIsDoorOpen);
            break;
        case 7: // LOCKDOOR
            object.physicalFlags |= PedPhysicalFlag::kDisableMoveForce | PedPhysicalFlag::kDisableCollisionForce |
                PedPhysicalFlag::kCollidable;
            object.objectFlags = (object.objectFlags & ~PedObjectFlag::kIsDoorOpen) | PedObjectFlag::kIsDoorMoving;
            break;
        case 8: // HANGING
            object.physicalFlags |= PedPhysicalFlag::kInfiniteMass;
            object.centreOfMass = {0.0f, 0.0f, model.boxMin.z * 0.8f};
            break;
        case 9: // OB_COL_POOLBALL
            object.physicalFlags = (object.physicalFlags & ~PedPhysicalFlag::kApplyGravity) | PedPhysicalFlag::kDisableZ;
            break;
        default:
            break;
        }
    }
    // 0x59F8DC: models that sway in the wind get a low centre of mass.
    if (swaysInWind && (object.physicalFlags & PedPhysicalFlag::kDisableCollisionForce) == 0) {
        object.centreOfMass.z = (model.boxMax.z - model.boxMin.z) * 0.2f + model.boxMin.z;
    }
    if (lampPost) {
        object.objectFlags |= PedObjectFlag::kIsLampPost;
    }
    return object;
}

void PedPhysicsWorld::SetObject(std::int32_t entity, const PedPhysicsObject& object) {
    const auto index = static_cast<std::size_t>(entity);
    if (index >= objects_.size()) {
        objects_.resize(index + 1);
        hasObject_.resize(index + 1, false);
    }
    objects_[index] = object;
    hasObject_[index] = true;
}

void PedPhysicsWorld::SetVehicle(std::int32_t entity, const PedPhysicsVehicle& vehicle) {
    const auto index = static_cast<std::size_t>(entity);
    if (index >= vehicles_.size()) {
        vehicles_.resize(index + 1);
    }
    vehicles_[index] = vehicle;
}

PedPhysicsVehicle& PedPhysicsWorld::Vehicle(std::int32_t entity) {
    const auto index = static_cast<std::size_t>(entity);
    if (index >= vehicles_.size()) {
        vehicles_.resize(index + 1);
    }
    return vehicles_[index];
}

PedPhysicsObject& PedPhysicsWorld::Object(std::int32_t entity) {
    const auto index = static_cast<std::size_t>(entity);
    if (index >= objects_.size()) {
        objects_.resize(index + 1);
        hasObject_.resize(index + 1, false);
    }
    if (!hasObject_[index]) {
        const auto& placed = world_.BuildingAt(entity);
        objects_[index] = MakePedPhysicsObject(-1, nullptr, world_.Model(placed.model));
        hasObject_[index] = true;
    }
    return objects_[index];
}

namespace pedphys {
namespace {

using objphys::Body;

bool InRange(std::uint8_t piece) {
    return piece >= 13 && piece <= 16;
}

// CPhysical::ApplyMoveForce (0x5429F0) on the ped.
void PedApplyMoveForce(PedPhysicsState& ped, const Vector3& force) {
    if ((ped.physicalFlags & (PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) != 0) {
        return;
    }
    const float fz = (ped.physicalFlags & PedPhysicalFlag::kDisableZ) != 0 ? 0.0f : force.z;
    const float inverse = 1.0f / ped.mass;
    ped.moveSpeed.x = force.x * inverse + ped.moveSpeed.x;
    ped.moveSpeed.y = force.y * inverse + ped.moveSpeed.y;
    ped.moveSpeed.z = fz * inverse + ped.moveSpeed.z;
}

// CPhysical::ApplyFrictionMoveForce (0x5430A0) on the ped.
void PedApplyFrictionMoveForce(PedPhysicsState& ped, const Vector3& force) {
    if ((ped.physicalFlags & (PedPhysicalFlag::kInfiniteMass | PedPhysicalFlag::kDisableMoveForce)) != 0) {
        return;
    }
    const float fz = (ped.physicalFlags & PedPhysicalFlag::kDisableZ) != 0 ? 0.0f : force.z;
    const float inverse = 1.0f / ped.mass;
    ped.frictionMoveSpeed.x = force.x * inverse + ped.frictionMoveSpeed.x;
    ped.frictionMoveSpeed.y = force.y * inverse + ped.frictionMoveSpeed.y;
    ped.frictionMoveSpeed.z = fz * inverse + ped.frictionMoveSpeed.z;
}

// CObject::SetIsStatic(false) (0x5A0760).
void ObjectSetNotStatic(PedPhysicsObject& object, const Matrix& matrix) {
    object.entityFlags &= ~PedEntityFlag::kIsStatic;
    if ((object.physicalFlags & PedPhysicalFlag::kDisableMoveForce) != 0 && object.doorStartAngle < -1000.0f) {
        object.doorStartAngle = static_cast<float>(std::atan2(-static_cast<double>(matrix.forward.x),
                                                              static_cast<double>(matrix.forward.y)));
    }
    object.physicalFlags &= ~PedPhysicalFlag::kDoorHitEndStop;
}

// CPhysical::ApplyCollision (0x5435C0), the one-body response, for a ped against the entity.
bool ApplyCollisionOneBody(Context& c, const Body& e, const ColPoint& point, float& intensity) {
    auto& ped = c.ped;
    const Vector3& n = point.normal;
    const float dot = (ped.moveSpeed.z * n.z + ped.moveSpeed.y * n.y) + n.x * ped.moveSpeed.x;
    if (!(dot < 0.0f)) {
        return false;
    }
    intensity = -(dot * ped.mass);
    PedApplyMoveForce(ped, {intensity * n.x, intensity * n.y, intensity * n.z});
    // 0x543676: CAudioEngine::ReportCollision with the impulse over m_fMass.
    objphys::ReportCollisionAudio(c.world, objphys::PedBody(ped), e, point.surfaceA, point.surfaceB, point,
                                  intensity / ped.mass);
    return true;
}

// The static entity of ApplyCollision (0x5488F8): an object is pushed only past its uproot
// limit (0x54898D); a vehicle loses bIsStatic through CEntity::SetIsStatic (0x403E20, the
// vtable's +0x10, 0x54897F) unless it has bDisableCollisionForce, which takes the one-body
// response (0x548961). Returns 0 to go on, 1 / 2 for a response that returns true / false.
int StaticEntityResponse(Context& c, Body& e, const ColPoint& point, float& thisIntensity, float& entityIntensity) {
    auto& ped = c.ped;
    auto& world = c.world;
    const Vector3& n = point.normal;
    const float dot = (ped.moveSpeed.z * n.z + ped.moveSpeed.y * n.y) + n.x * ped.moveSpeed.x;
    if (dot < 0.0f) {
        if (!e.object) {
            // 0x54895B: a vehicle or a ped.
            if (e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
                return ApplyCollisionOneBody(c, e, point, thisIntensity) ? 1 : 2;
            }
            *e.entityFlags &= ~PedEntityFlag::kIsStatic;
        } else {
            PedPhysicsObject& object = *e.object;
            thisIntensity = -(dot * ped.mass);
            entityIntensity = thisIntensity;
            if (e.Has(PedPhysicalFlag::kDisableCollisionForce) || !(object.info.uprootLimit < 9999.0f) ||
                !(thisIntensity > object.info.uprootLimit)) {
                return ApplyCollisionOneBody(c, e, point, thisIntensity) ? 1 : 2;
            }
            if (object.glass) {
                // CGlass::WindowRespondsToCollision (0x71BC40) is the host's.
                world.windowCollisions.push_back({e.id, thisIntensity, point.point, ped.moveSpeed, 0});
            } else if (!e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
                ObjectSetNotStatic(object, *e.m);
                // CPlayerInfo::m_nHavocCaused += 2 and CStats::IncrementStat(125, rand) follow.
                ++world.propertyDamage;
            }
        }
    }
    if (e.Static()) {
        return 2;
    }
    if (!e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        // CPhysical::AddToMovingList (0x542800).
        if (e.object) {
            world.AddToMovingList(e.id);
        } else if (e.vehicle) {
            e.vehicle->inMovingList = true;
        }
    }
    return 0;
}

}

float PlayerVehicleMassFactor(const PedPhysicsState& ped, const objphys::Body& e, bool& applies) {
    // 0x548705 / 0x54A33A: the player against a vehicle that is abandoned or wrecked, or after
    // the player hit a wall, feels the vehicle's mass above 2000 only weakly.
    applies = IsPlayer(ped) && e.vehicle &&
        (e.vehicle->status == 4 || e.vehicle->status == 5 || (ped.entityFlags & PedEntityFlag::kHasHitWall) != 0);
    if (!applies) {
        return 0.0f;
    }
    float excess = *e.mass - 2000.0f;
    if (excess < 0.0f) {
        excess = 0.0f;
    }
    return 1.0f / (excess * 0.0002f + 1.0f);
}

namespace {

// CPhysical::ApplyCollision(CEntity*, CColPoint&, float&, float&) (0x548680) with the ped
// as this and an object or vehicle as the entity.
bool ApplyCollisionTwoBody(Context& c, Body& e, const ColPoint& point, float& thisIntensity,
                           float& entityIntensity) {
    auto& ped = c.ped;
    objphys::Trace("Collision2", objphys::PedBody(ped));
    auto& world = c.world;
    const Matrix& matrix = *e.m;
    const std::uint32_t pf = ped.physicalFlags;
    // 0x548690: the mass factors.
    float thisMassFactor;
    if (e.Has(PedPhysicalFlag::kDisableTurnForce) && (pf & PedPhysicalFlag::kDisableMoveForce) == 0) {
        thisMassFactor = 10.0f;
    } else {
        thisMassFactor = (pf & 1u) != 0 ? 2.0f : 1.0f;
    }
    float entityMassFactor = 1.0f;
    bool standingOnEntity = false;
    if ((pf & PedPhysicalFlag::kDisableTurnForce) != 0) {
        bool heavy = false;
        const float factor = PlayerVehicleMassFactor(ped, e, heavy);
        if (heavy) {
            entityMassFactor = factor;
        } else if (!e.Has(PedPhysicalFlag::kDisableMoveForce)) {
            entityMassFactor = 10.0f;
        }
        if (ped.standingOnEntity == e.id) {
            standingOnEntity = true;
            entityMassFactor = 10.0f;
        }
    } else {
        entityMassFactor = e.Has(1u) ? 2.0f : 1.0f;
    }
    // 0x5487DC: an entity with bDisableCollisionForce and no bCollidable (nothing is attached).
    bool collisionForceDisabled = false;
    if (e.Has(PedPhysicalFlag::kDisableCollisionForce) && !e.Has(PedPhysicalFlag::kCollidable)) {
        collisionForceDisabled = true;
        standingOnEntity = false;
    }
    Vector3 entityCom = Multiply3x3(matrix, e.centreOfMass);
    if (e.Has(PedPhysicalFlag::kInfiniteMass)) {
        entityCom = {};
    }
    const Vector3& n = point.normal;
    if (e.Static() && !collisionForceDisabled) {
        if ((pf & PedPhysicalFlag::kDisableTurnForce) == 0) {
            return false;  // not a walking ped
        }
        const int r = StaticEntityResponse(c, e, point, thisIntensity, entityIntensity);
        if (r != 0) {
            return r == 1;
        }
    }
    if ((pf & PedPhysicalFlag::kDisableTurnForce) != 0 && e.Has(PedPhysicalFlag::kDisableTurnForce)) {
        // 0x548AB5: two bodies without turn force - two peds (PedPhysicsPeds.cpp).
        objphys::Body b = objphys::PedBody(ped);
        return objphys::ApplyCollisionTwoPeds(world, b, e, point, thisIntensity, entityIntensity);
    }
    if ((pf & PedPhysicalFlag::kDisableTurnForce) == 0) {
        ++world.unportedResponses;  // a ped always has bDisableTurnForce
        return false;
    }
    // 0x5492D7: the ped against a body that turns.
    const Vector3& at = matrix.position;
    const Vector3 distance{point.point.x - at.x, point.point.y - at.y, point.point.z - at.z};
    const Vector3 entitySpeed = objphys::GetSpeed(e, distance);
    if (e.vehicle && e.Has(0x4000000u) && point.surfaceB == 0x41) {
        // 0x54933E: CVehicle::AddMovingCollisionSpeed (vtable +0xC4) of a vehicle with moving
        // parts (bAddMovingCollisionSpeed) is not ported.
        ++world.unportedResponses;
    }
    const float thisDot = (ped.moveSpeed.z * n.z + ped.moveSpeed.y * n.y) + ped.moveSpeed.x * n.x;
    const float entityDot = (entitySpeed.z * n.z + entitySpeed.y * n.y) + entitySpeed.x * n.x;
    const float thisMass = thisMassFactor * ped.mass;
    const Vector3 difference{distance.x - entityCom.x, distance.y - entityCom.y, distance.z - entityCom.z};
    const Vector3 cross = CrossProduct(difference, n);
    const float squared = (cross.x * cross.x + cross.y * cross.y) + cross.z * cross.z;
    float entityMass;
    if (e.Has(PedPhysicalFlag::kDisableMoveForce)) {
        entityMass = squared / (entityMassFactor * *e.turnMass);
    } else {
        entityMass = squared / (entityMassFactor * *e.turnMass) + 1.0f / (entityMassFactor * *e.mass);
    }
    entityMass = 1.0f / entityMass;
    float speed;
    if (collisionForceDisabled) {
        speed = entityDot;
    } else {
        speed = (entityMass * entityDot + thisMass * thisDot) / (entityMass + thisMass);
    }
    const float thisDifference = thisDot - speed;
    if (!(thisDifference < 0.0f)) {
        return false;
    }
    const float elasticity = (*e.elasticity + ped.elasticity) * 0.5f;
    const float thisAfter = (ped.entityFlags & PedEntityFlag::kHasHitWall) != 0 ? speed
                                                                              : speed - elasticity * thisDifference;
    const float entityAfter = (*e.entityFlags & PedEntityFlag::kHasHitWall) != 0
        ? speed
        : speed - (entityDot - speed) * elasticity;
    thisIntensity = (thisAfter - thisDot) * thisMass;
    entityIntensity = -((entityAfter - entityDot) * entityMass);
    const float thisScale = thisIntensity / thisMassFactor;
    Vector3 thisForce{thisScale * n.x, thisScale * n.y, thisScale * n.z};
    const float entityScale = -(entityIntensity / entityMassFactor);
    const Vector3 entityForce{entityScale * n.x, entityScale * n.y, entityScale * n.z};
    if ((pf & PedPhysicalFlag::kDisableCollisionForce) == 0) {
        if (thisForce.z < 0.0f) {
            thisForce.z = 0.0f;
        }
        if (standingOnEntity) {
            thisForce.x = thisForce.x + thisForce.x;
            thisForce.y = thisForce.y + thisForce.y;
        }
        PedApplyMoveForce(ped, thisForce);
    }
    if (!e.Has(PedPhysicalFlag::kDisableCollisionForce) && !standingOnEntity) {
        if ((*e.entityFlags & PedEntityFlag::kIsInSafePosition) != 0) {
            // CPhysical::UnsetIsInSafePosition (0x548320): the entity, already processed this
            // pass, steps back so it is processed again.
            if (e.object) {
                objphys::ObjectUnsetIsInSafePosition(world, e.id);
            } else {
                ++world.unportedResponses;  // a vehicle: the host keeps them out of a safe position
            }
        }
        objphys::ApplyForce(e, entityForce, distance, true);
    }
    // 0x5496A1, 0x5496D5: both bodies report the contact, each with its own impulse.
    const objphys::Body self = objphys::PedBody(ped);
    objphys::ReportCollisionAudio(world, self, e, point.surfaceA, point.surfaceB, point, thisIntensity / thisMass);
    objphys::ReportCollisionAudio(world, e, self, point.surfaceB, point.surfaceA, point, entityIntensity / entityMass);
    return true;
}

// CPhysical::ApplyFriction(CPhysical*, float, CColPoint&) (0x545980) with the ped as this
// (bDisableTurnForce) and an object that turns; against a vehicle it returns false at once
// (0x545BC1).
bool ApplyFrictionTwoBody(Context& c, Body& e, float friction, const ColPoint& point) {
    auto& ped = c.ped;
    objphys::Trace("Friction2", objphys::PedBody(ped));
    const Matrix& matrix = *e.m;
    if ((ped.physicalFlags & PedPhysicalFlag::kDisableTurnForce) != 0 && e.Has(PedPhysicalFlag::kDisableTurnForce)) {
        // 0x5459AA: two peds (PedPhysicsPeds.cpp).
        objphys::Body b = objphys::PedBody(ped);
        return objphys::ApplyFrictionTwoPeds(c.world, b, e, friction, point);
    }
    if ((ped.physicalFlags & PedPhysicalFlag::kDisableTurnForce) == 0) {
        ++c.world.unportedResponses;  // a ped always has bDisableTurnForce
        return false;
    }
    if (e.vehicle) {
        return false;
    }
    const Vector3& n = point.normal;
    const Vector3& at = matrix.position;
    const Vector3 distance{point.point.x - at.x, point.point.y - at.y, point.point.z - at.z};
    const Vector3 entitySpeed = objphys::GetSpeed(e, distance);
    const Vector3& v = ped.moveSpeed;
    const float thisDot = (n.z * v.z + n.y * v.y) + v.x * n.x;
    const float entityDot = (entitySpeed.y * n.y + entitySpeed.z * n.z) + entitySpeed.x * n.x;
    const Vector3 thisTangent{v.x - thisDot * n.x, v.y - thisDot * n.y, v.z - thisDot * n.z};
    const Vector3 entityTangent{entitySpeed.x - entityDot * n.x, entitySpeed.y - entityDot * n.y,
                                entitySpeed.z - entityDot * n.z};
    // 0x545CB3: both lengths are computed on the x87 stack and stored as floats.
    const float thisLength = StackLength(thisTangent.z, thisTangent.y, thisTangent.x);
    const float entityLength = StackLength(entityTangent.z, entityTangent.y, entityTangent.x);
    const float inverse = 1.0f / thisLength;
    const Vector3 direction{thisTangent.x * inverse, thisTangent.y * inverse, thisTangent.z * inverse};
    Vector3 com = Multiply3x3(matrix, e.centreOfMass);
    const Vector3 difference{distance.x - com.x, distance.y - com.y, distance.z - com.z};
    const Vector3 cross = CrossProduct(difference, direction);
    const float squared = (cross.x * cross.x + cross.y * cross.y) + cross.z * cross.z;
    const float entityMass = 1.0f / (squared / *e.turnMass + 1.0f / *e.mass);
    const float thisMass = ped.mass;
    const float speed = (entityLength * entityMass + thisMass * thisLength) / (entityMass + thisMass);
    if (!(thisLength - speed > 0.0f)) {
        return false;
    }
    float thisChange = (speed - thisLength) * thisMass;
    float entityChange = (speed - entityLength) * entityMass;
    const float limit = c.timeStep() * friction;
    const float negative = -limit;
    if (thisChange < negative) {
        thisChange = negative;
    }
    if (entityChange > limit) {
        entityChange = limit;
    }
    PedApplyFrictionMoveForce(ped, {direction.x * thisChange, direction.y * thisChange, direction.z * thisChange});
    if (!e.Has(PedPhysicalFlag::kDisableCollisionForce)) {
        objphys::ApplyFrictionForce(
            e, {direction.x * entityChange, direction.y * entityChange, direction.z * entityChange}, distance);
    }
    return true;
}

}

bool TwoBodyResponse(Context& c, std::int32_t entity, const PreCollision& pre, bool& result) {
    auto& ped = c.ped;
    auto& world = c.world;
    Body e = objphys::PhysicalBody(world, entity);
    SetScanCode(world, entity);
    const int count = ProcessEntityCollision(c, entity, world.colPoints);
    if (count <= 0) {
        return false;
    }
    float& thisIntensity = c.thisIntensity;
    float& entityIntensity = c.entityIntensity;
    float thisMax = 0.0f, entityMax = 0.0f;
    int soft = 0;
    Body pedBody = objphys::PedBody(ped);
    const auto entityRecord = [&](float intensity, const ColPoint& point) {
        objphys::SetDamagedPieceRecord(world, e, intensity, ped.worldId, &pedBody, point, -1.0f);
    };
    const auto soften = [&](const ColPoint& point) {
        // CPhysical::ApplySoftCollision with two bodies (0x54A2C0): a stuck ped, or a contact
        // with pieces 13..16 (ObjectPhysicsCollision.cpp).
        ++soft;
        ColPoint copy = point;
        objphys::ApplySoftCollisionTwo(world, pedBody, e, copy, thisIntensity, entityIntensity);
    };
    const auto collide = [&](const ColPoint& point) {
        if (!ApplyCollisionTwoBody(c, e, point, thisIntensity, entityIntensity)) {
            return false;
        }
        if (thisIntensity > thisMax) {
            thisMax = thisIntensity;
        }
        if (entityIntensity > entityMax) {
            entityMax = entityIntensity;
        }
        SetDamagedPieceRecord(c, thisIntensity, entity, point, 1.0f);
        entityRecord(entityIntensity, point);
        return true;
    };
    const auto rub = [&](const ColPoint& point) {
        const float friction = world.Surfaces().GetAdhesiveLimit(point.surfaceA, point.surfaceB) /
            static_cast<float>(count);
        if (e.Static()) {
            if (ApplyFriction(c, friction, point)) {
                ped.entityFlags |= PedEntityFlag::kHasContacted;
            }
        } else if (ApplyFrictionTwoBody(c, e, friction, point)) {
            ped.entityFlags |= PedEntityFlag::kHasContacted;
            *e.entityFlags |= PedEntityFlag::kHasContacted;
        }
    };
    const bool pedContacted = (ped.entityFlags & PedEntityFlag::kHasContacted) != 0;
    const bool entityContacted = (*e.entityFlags & PedEntityFlag::kHasContacted) != 0;
    if (pedContacted && entityContacted) {
        for (int i = 0; i < count; ++i) {
            const ColPoint& point = world.colPoints[static_cast<std::size_t>(i)];
            if (pre.stuck || InRange(point.pieceA) || InRange(point.pieceB)) {
                soften(point);
                if (InRange(point.pieceB)) {
                    entityRecord(entityIntensity, point);
                }
                continue;
            }
            collide(point);
        }
    } else if (pedContacted || entityContacted) {
        // 0x54BE5E / 0x54C135: the contacted body's friction speeds are set aside and come
        // back if this contact gives it no friction.
        const bool forPed = pedContacted;
        Vector3& frictionMove = forPed ? ped.frictionMoveSpeed : *e.frictionMove;
        Vector3& frictionTurn = forPed ? ped.frictionTurnSpeed : *e.frictionTurn;
        std::uint32_t& flags = forPed ? ped.entityFlags : *e.entityFlags;
        const Vector3 savedMove = frictionMove, savedTurn = frictionTurn;
        flags &= ~PedEntityFlag::kHasContacted;
        frictionMove = {};
        frictionTurn = {};
        for (int i = 0; i < count; ++i) {
            const ColPoint& point = world.colPoints[static_cast<std::size_t>(i)];
            if (pre.stuck || InRange(point.pieceA) || InRange(point.pieceB)) {
                soften(point);
                if (InRange(point.pieceB)) {
                    entityRecord(entityIntensity, point);
                }
                continue;
            }
            if (collide(point)) {
                rub(point);
            }
        }
        if ((flags & PedEntityFlag::kHasContacted) == 0) {
            flags |= PedEntityFlag::kHasContacted;
            frictionMove = savedMove;
            frictionTurn = savedTurn;
        }
    } else {
        for (int i = 0; i < count; ++i) {
            const ColPoint& point = world.colPoints[static_cast<std::size_t>(i)];
            // 0x54C40C: pieceA is tested twice, pieceB not at all.
            if (pre.stuck || InRange(point.pieceA)) {
                soften(point);
                if (InRange(point.pieceB)) {
                    entityRecord(entityIntensity, point);
                }
                continue;
            }
            if (collide(point)) {
                rub(point);
            }
        }
    }
    // 0x54C586: the ped (this) against a vehicle calls CPed::KillPedWithCar only for a train
    // (0x54C5EA, m_nVehicleSubType 6, with twice the ped's largest intensity); the vehicle's own
    // pass makes the other calls. Trains are not ported.
    if (e.vehicle && e.vehicle->vehicleSubType == PedVehicleType::kTrain) {
        ++world.unportedResponses;
    }
    std::uint8_t& status = e.vehicle ? e.vehicle->status : e.object ? e.object->status : e.ped->status;
    if (status == 2) {  // 0x54C900: STATUS_SIMPLE -> STATUS_PHYSICS
        status = 3;
        if (e.vehicle) {
            world.vehiclesToRealPhysics.push_back(entity);  // CCarCtrl::SwitchVehicleToRealPhysics (0x54C91B)
        }
    }
    if (world.secondShift) {
        result = true;
        return false;
    }
    return count > soft;
}

}
}
