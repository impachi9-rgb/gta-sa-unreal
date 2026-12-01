#pragma once

#include "PedPhysicsInternal.h"

// CPhysical with a CObject as `this`, from the gta_sa.exe 1.0 US disassembly. The x87 runs at
// precision control 24: memory operands are floats and every operation rounds its exact
// result to a 24-bit mantissa, but values kept on the stack have the extended exponent range.
// X87() reproduces that in double (single rounding of a double result of two 24-bit operands
// is exact for + - * / and sqrt); results the exe stores are floats.
namespace sa {
struct VehiclePhysicsState;
class VehiclePhysicsWorld;
}

namespace sa::vehphys {
// CPhysical::UnsetIsInSafePosition (0x548320) of a vehicle (VehiclePhysicsVehicles.cpp).
void CarUnsetIsInSafePosition(VehiclePhysicsWorld& world, VehiclePhysicsState& car);
}

namespace sa::objphys {

using pedphys::Round24;

inline double X(double v) { return Round24(v); }

// A CPhysical taking part in a collision: the ped, a world object or a vehicle. Pointers into
// the state that the exe reads from the entity's fields.
struct Body {
    std::int32_t id{};               // CollisionWorld entity index, or a ped's id (PedPhysicsState::worldId)
    PedPhysicsState* ped{};
    PedPhysicsObject* object{};
    PedPhysicsVehicle* vehicle{};
    // A vehicle stepped by its own physics (VehiclePhysicsVehicles.cpp), with the world whose
    // time step its CPhysical::ApplySpeed reads.
    struct sa::VehiclePhysicsState* car{};
    class sa::VehiclePhysicsWorld* carWorld{};
    // The car this body stands for as a CEntity in the sounds (eEntityType 2, its model and
    // world entity), for a car that passes through these routines without Body::car
    // (VehiclePhysicsObjects.cpp: the car against an object). The physics never reads it.
    const struct sa::VehiclePhysicsState* carIdentity{};
    Matrix* m{};
    Vector3* move{};
    Vector3* turn{};
    Vector3* frictionMove{};
    Vector3* frictionTurn{};
    float* mass{};
    float* turnMass{};
    float* elasticity{};
    std::uint32_t* entityFlags{};
    std::uint32_t* physicalFlags{};
    Vector3 centreOfMass{};           // m_vecCentreOfMass (+0xA4); the ped's is zero

    bool IsPed() const { return ped != nullptr; }
    bool Static() const {
        return (*entityFlags & (PedEntityFlag::kIsStatic | PedEntityFlag::kIsStaticWaitingForCollision)) != 0;
    }
    bool Has(std::uint32_t physicalFlag) const { return (*physicalFlags & physicalFlag) != 0; }
};

Body PedBody(PedPhysicsState& ped);

// A debugging hook the comparison test sets: called at the entry of the CPhysical routines
// with `this` (entity index or kPedPhysicsPed) and its speeds, as the oracle's --trace prints.
SA_CORE_API extern void (*gTrace)(const char* what, std::int32_t self, const Vector3& move, const Vector3& turn,
                                   std::uint32_t entityFlags);
inline void Trace(const char* what, const Body& b) {
    if (gTrace) {
        gTrace(what, b.id, *b.move, *b.turn, *b.entityFlags);
    }
}
Body ObjectBody(PedPhysicsWorld& world, std::int32_t entity);
// A vehicle of the CollisionWorld vehicle lists, and either kind of physical entity by its kind.
Body VehicleBody(PedPhysicsWorld& world, std::int32_t entity);
// What CAudioEngine::ReportCollision reads of a body (AudioCollision.h), taken now.
AudioCollisionBody AudioBodyOf(const Body& b);
// CAudioEngine::ReportCollision (0x506EB0) as the responses call it: impulse over the
// effective mass, relVelSq 1, neither forced.
void ReportCollisionAudio(PedPhysicsWorld& world, const Body& a, const Body& b, std::uint8_t surfaceA,
                          std::uint8_t surfaceB, const ColPoint& point, float impulse);
Body PhysicalBody(PedPhysicsWorld& world, std::int32_t entity);

// CPhysical helpers on any body (0x5429F0, 0x542A50, 0x542B50, 0x5430A0, 0x543220, 0x542CE0).
void ApplyMoveForce(Body& b, Vector3 force);
void ApplyTurnForce(Body& b, Vector3 force, Vector3 point);
void ApplyForce(Body& b, Vector3 force, Vector3 point, bool updateTurn);
void ApplyFrictionMoveForce(Body& b, Vector3 force);
void ApplyFrictionForce(Body& b, Vector3 force, Vector3 point);
Vector3 GetSpeed(const Body& b, const Vector3& offset);
Vector3 CentreOfMassWorld(const Body& b);  // Multiply3x3(matrix, centre of mass)

// CPhysical::ApplyMoveSpeed / ApplyTurnSpeed / ApplySpeed (0x542DD0, 0x542E20, 0x547B80) and
// UnsetIsInSafePosition (0x548320) for an object; CTimer::ms_fTimeStep is world.timeStep.
void ObjectApplySpeed(PedPhysicsWorld& world, std::int32_t entity);
void ObjectUnsetIsInSafePosition(PedPhysicsWorld& world, std::int32_t entity);
// CObject::SetIsStatic (0x5A0760).
void ObjectSetIsStatic(PedPhysicsObject& object, const Matrix& matrix, bool isStatic);
// CPhysical::AddToMovingList (0x542800) / RemoveFromMovingList (0x542860).
void AddToMovingList(PedPhysicsWorld& world, std::int32_t entity);
void RemoveFromMovingList(PedPhysicsWorld& world, std::int32_t entity);

// CPhysical::AddCollisionRecord (0x543490) and SetDamagedPieceRecord (0x5428C0) with any
// pair of bodies (`with` may be a building index, then other is null).
void AddCollisionRecord(PedPhysicsWorld& world, Body& b, std::int32_t with);
void SetDamagedPieceRecord(PedPhysicsWorld& world, Body& b, float intensity, std::int32_t with, const Body* other,
                           const ColPoint& point, float distanceMult);

// The responses with an object as `this` (ObjectPhysicsCollision.cpp).
bool ApplyCollisionAlt(PedPhysicsWorld& world, Body& b, const ColPoint& point, float& intensity, Vector3& outMove,
                       Vector3& outTurn);                                                 // 0x544D50
bool ApplyFriction(PedPhysicsWorld& world, Body& b, float friction, const ColPoint& point); // 0x5454C0
// 0x5435C0. entity: the CEntity the response reports to CAudioEngine::ReportCollision (0x543676);
// nullptr where the caller does not report yet (the ped's soft response, see the note).
bool ApplyCollisionOne(PedPhysicsWorld& world, Body& b, const ColPoint& point, float& intensity,
                       const Body* entity); // 0x5435C0
bool ApplySoftCollisionOne(PedPhysicsWorld& world, Body& b, const ColPoint& point, float& intensity); // 0x543890
bool ApplyCollisionTwo(PedPhysicsWorld& world, Body& b, Body& e, ColPoint& point, float& thisIntensity,
                       float& entityIntensity);                                          // 0x548680
bool ApplyFrictionTwo(PedPhysicsWorld& world, Body& b, Body& e, float friction, const ColPoint& point); // 0x545980
bool ApplySoftCollisionTwo(PedPhysicsWorld& world, Body& b, Body& e, ColPoint& point, float& thisIntensity,
                           float& entityIntensity);                                      // 0x54A2C0
// CPhysical::UnsetIsInSafePosition (0x548320) of any body, when it is in a safe position.
void UnsetIsInSafePosition(PedPhysicsWorld& world, Body& e);

// The same three responses between two bodies without turn force - two peds
// (PedPhysicsPeds.cpp): the branches 0x548AB5, 0x5459AA and 0x54A8A8.
bool ApplyCollisionTwoPeds(PedPhysicsWorld& world, Body& b, Body& e, const ColPoint& point, float& thisIntensity,
                           float& entityIntensity);
bool ApplyFrictionTwoPeds(PedPhysicsWorld& world, Body& b, Body& e, float friction, const ColPoint& point);
bool ApplySoftCollisionTwoPeds(PedPhysicsWorld& world, Body& b, Body& e, const ColPoint& point, float& thisIntensity,
                               float& entityIntensity);

}

namespace sa::pedphys {
// The entity mass factor of ApplyCollision (0x548705) and ApplySoftCollision (0x54A33A) for the
// player against a vehicle that is abandoned or wrecked, or after the player hit a wall:
// 1 / (1 + max(0, mass - 2000) * 0.0002). applies is false for every other pair.
float PlayerVehicleMassFactor(const PedPhysicsState& ped, const objphys::Body& e, bool& applies);
}
