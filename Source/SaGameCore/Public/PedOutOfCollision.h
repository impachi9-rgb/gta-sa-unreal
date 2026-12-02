#pragma once

#include "Collision.h"
#include "PedPhysics.h"
#include "SaCoreExport.h"

#include <cstdint>

// A ped leaving a vehicle is put where it does not stand in a wall, from the gta_sa.exe 1.0 US
// disassembly (gta-reversed as the map of names): CTaskSimpleCarSetPedOut::PositionPedOutOfCollision
// (0x6479B0) and CPed::PositionPedOutOfCollision (0x5E0820). docs/notes/leave-car.ru.md, bug 317.
namespace sa {

// What the two functions read of the vehicle and write back to it.
struct OutOfCollisionVehicle {
    Matrix matrix;                      // CPlaceable::m_matrix
    Vector3 boxMin{}, boxMax{};         // its CColModel's bounding box (CEntity::GetColModel)
    std::int32_t vehicleType{};         // m_nVehicleType (+0x590): 0 automobile, 5 boat, 9 bike
    bool onItsSide{};                   // CVehicle::IsOnItsSide (0x6D1DD0)
    std::int32_t attachedTo{-1};        // CPhysical::m_pAttachedTo (+0xFC), a world entity or -1
    Vector3 moveSpeed{}, turnSpeed{};   // m_vecMoveSpeed, m_vecTurnSpeed
};

// The world tests of the two functions. While they run, CWorld::pIgnoreEntity is the vehicle: the
// host's line tests skip it.
class SA_CORE_API OutOfCollisionWorld {
public:
    virtual ~OutOfCollisionWorld() = default;
    // CPhysical::CheckCollision (0x54D920) of the ped at its matrix, with the flags the caller set.
    virtual bool CheckCollision(PedPhysicsState& ped) = 0;
    // CWorld::GetIsLineOfSightClear(from, to, buildings, objects) (0x56A490).
    virtual bool LineOfSightClear(const Vector3& from, const Vector3& to) = 0;
    // CCarEnterExit::GetPositionToOpenCarDoor (0x64E740) of the vehicle.
    virtual Vector3 PositionToOpenCarDoor(std::int32_t door) = 0;
    // CWorld::TestSphereAgainstWorld(centre, radius, the vehicle ignored, buildings, vehicles)
    // (0x569E20): the entity hit, or -1.
    virtual std::int32_t TestSphereAgainstWorld(const Vector3& centre, float radius) = 0;
    // CPathFind::FindNodeClosestToCoors(point, type, 999999.875, switched-off nodes too) (0x44F460)
    // and CPathNode::GetPosition: false when no node was found. pedNodes picks PATH_TYPE_PED (1).
    virtual bool ClosestPathNode(const Vector3& point, bool pedNodes, Vector3& node) = 0;
    // CPedPlacement::FindZCoorForPed (0x616920); CWorld::pIgnoreEntity is clear when it runs.
    virtual void FindZCoorForPed(Vector3& point) = 0;
};

// CPed::PositionPedOutOfCollision (0x5E0820) of a ped by a vehicle that is not a boat: first the
// door's position (a bike leaving by door 10 or 11 also tries 8 or 9), else the ped's own place
// moved to the side of the box, four places along that side, behind, in front, two on the other
// side and (an automobile) on the roof, each tried with CheckCollision and a clear line from the
// vehicle. A place found clears the ped's speeds (and, unless the vehicle is a bike and
// findClosestNode is false, sets the vehicle's to (0, 0, -0.05)). Without one and with
// findClosestNode the nearer path node is taken, put on the ground and the speeds set as for a
// place (the vehicle's z speed then 0.02). Returns whether the ped was placed; the ped is left at
// the last place tried otherwise. A ped already placed (bDonePositionOutOfCollision) is not moved.
SA_CORE_API bool PositionPedOutOfCollision(PedPhysicsState& ped, OutOfCollisionVehicle& vehicle, std::int32_t door,
                                           bool findClosestNode, OutOfCollisionWorld& world);

// CTaskSimpleCarSetPedOut::PositionPedOutOfCollision (0x6479B0) for a vehicle that is not a boat:
// the ped faces the vehicle's heading; when a 0.4 sphere 0.2 below or above the ped hits something
// other than the entity the vehicle is attached to, or the line from the vehicle to the ped is blocked,
// CPed::PositionPedOutOfCollision(door, findClosestNode true) moves it. Returns whether it ran.
// The boat branch (the ped stands on the boat) is not ported: false, nothing changed.
SA_CORE_API bool CarSetPedOutPositionPedOutOfCollision(PedPhysicsState& ped, OutOfCollisionVehicle& vehicle,
                                                       std::int32_t door, OutOfCollisionWorld& world);

// CVehicle::IsOnItsSide (0x6D1DD0): the matrix's right.z at least 0.8 or at most -0.8.
SA_CORE_API bool VehicleIsOnItsSide(const Matrix& m);

// bDonePositionOutOfCollision (CPed +0x474 bit 0, pedFlags[2]).
inline constexpr std::uint32_t kPedDonePositionOutOfCollision = 0x1;

// CPhysical::CheckCollision (0x54D920) of a ped at its matrix, nothing restored: the world test
// CPed::PositionPedOutOfCollision makes.
SA_CORE_API bool CheckPedCollision(PedPhysicsWorld& world, PedPhysicsState& ped);

}
