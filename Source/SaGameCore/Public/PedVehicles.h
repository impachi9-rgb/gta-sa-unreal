#pragma once

#include "PedPhysics.h"
#include "SaCoreExport.h"
#include "VehiclePhysics.h"

// The vehicles of the walking peds' world. In CWorld::Process every CPhysical of the moving
// list runs ProcessControl, then the collision passes and the shift passes, each over the
// whole list. Here a vehicle's physics (VehiclePhysicsWorld) and the peds' (PedPhysicsWorld)
// step one after the other, so each step the host copies a vehicle's CPhysical state into the
// ped world before the peds' frame and takes back what the peds' collision changed after it
// (docs/notes/ped-vehicles.ru.md).
namespace sa {

// CVehicle::m_nVehicleType / m_nVehicleSubType of a ported vehicle class.
SA_CORE_API std::uint32_t PedVehicleTypeOf(VehicleKind kind);
SA_CORE_API std::uint32_t PedVehicleSubTypeOf(VehicleKind kind);

// The ped world's copy of the vehicle before the peds' frame: the CPhysical fields, the status
// and model. The copy is never in a safe position: the peds are taken as processed before the
// vehicle in the moving list, so CPhysical::UnsetIsInSafePosition of the vehicle (not ported)
// is never needed. brightness is CPhysical::m_fContactSurfaceBrightness of the vehicle
// (VehiclePhysicsState::contactSurfaceBrightness).
SA_CORE_API void SyncPedPhysicsVehicle(const VehiclePhysicsState& vehicle, PedPhysicsVehicle& out);

// What the peds' collision changed, back into the vehicle after their frame: the move, turn and
// friction speeds, bIsStatic, the physical flags (bOnSolidSurface), the status (STATUS_SIMPLE
// becomes STATUS_PHYSICS) and the collision and damage records. The vehicle's own
// ProcessControl clears the records again at its next step, as in the exe.
SA_CORE_API void ApplyPedPhysicsVehicle(const PedPhysicsVehicle& in, VehiclePhysicsState& vehicle);

}
