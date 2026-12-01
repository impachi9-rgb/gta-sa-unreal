#include "PedVehicles.h"

namespace sa {

std::uint32_t PedVehicleTypeOf(VehicleKind kind) {
    switch (kind) {
    case VehicleKind::Boat:
        return PedVehicleType::kBoat;
    case VehicleKind::Bike:
    case VehicleKind::Bmx:
        return PedVehicleType::kBike;  // CBmx is a CBike (m_nVehicleType VEHICLE_TYPE_BIKE)
    default:
        return PedVehicleType::kAutomobile;
    }
}

std::uint32_t PedVehicleSubTypeOf(VehicleKind kind) {
    return kind == VehicleKind::Bmx ? PedVehicleType::kBmx : PedVehicleTypeOf(kind);
}

void SyncPedPhysicsVehicle(const VehiclePhysicsState& v, PedPhysicsVehicle& out) {
    out.entityFlags = v.entityFlags & ~PedEntityFlag::kIsInSafePosition;
    out.physicalFlags = v.physicalFlags;
    out.status = v.status;
    out.vehicleType = PedVehicleTypeOf(v.kind);
    out.vehicleSubType = v.subTypeOverride != 0 ? static_cast<std::uint32_t>(v.subTypeOverride) : PedVehicleSubTypeOf(v.kind);
    out.modelId = v.modelId;
    out.moveSpeed = v.moveSpeed;
    out.turnSpeed = v.turnSpeed;
    out.frictionMoveSpeed = v.frictionMoveSpeed;
    out.frictionTurnSpeed = v.frictionTurnSpeed;
    out.mass = v.mass;
    out.turnMass = v.turnMass;
    out.elasticity = v.elasticity;
    out.centreOfMass = v.centreOfMass;
    out.contactSurfaceBrightness = v.contactSurfaceBrightness;
    out.lastCollisionTime = v.lastCollisionTime;
    out.numEntitiesCollided = v.numEntitiesCollided;
    out.collidedEntities = v.collidedEntities;
    out.damageIntensity = v.damageIntensity;
    out.damageEntity = v.damageEntity;
    out.pieceType = v.pieceType;
    out.lastCollisionImpactVelocity = v.lastCollisionImpactVelocity;
    out.lastCollisionPosn = v.lastCollisionPosn;
    out.inMovingList = false;
}

void ApplyPedPhysicsVehicle(const PedPhysicsVehicle& in, VehiclePhysicsState& v) {
    v.entityFlags = (v.entityFlags & ~PedEntityFlag::kIsStatic) | (in.entityFlags & PedEntityFlag::kIsStatic);
    v.physicalFlags = in.physicalFlags;
    v.status = in.status;
    v.moveSpeed = in.moveSpeed;
    v.turnSpeed = in.turnSpeed;
    v.frictionMoveSpeed = in.frictionMoveSpeed;
    v.frictionTurnSpeed = in.frictionTurnSpeed;
    v.lastCollisionTime = in.lastCollisionTime;
    v.numEntitiesCollided = in.numEntitiesCollided;
    v.collidedEntities = in.collidedEntities;
    v.damageIntensity = in.damageIntensity;
    v.damageEntity = in.damageEntity;
    v.pieceType = in.pieceType;
    v.lastCollisionImpactVelocity = in.lastCollisionImpactVelocity;
    v.lastCollisionPosn = in.lastCollisionPosn;
}

}
