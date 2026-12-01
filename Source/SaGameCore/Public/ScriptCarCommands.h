#pragma once

#include "SaCoreExport.h"

// What the script commands do to a vehicle's physics (gta_sa.exe 1.0 US, CRunningScript cases;
// docs/notes/car-ai-missions.ru.md, "INTRO1").

#include "VehiclePhysics.h"

#include <cstdint>
#include <functional>

namespace sa::scriptcar {

// SET_CAR_FORWARD_SPEED (0x04BA, case 0x48B900): m_vecMoveSpeed = forward * (speed / 60), the
// product (fmul by 0x859044, 1/60) stored as a float first. A helicopter (IS_HELI in the model
// flags, CVehicle::m_nVehicleClass 0) also gets its rotor speed (+0x84C) set to 0.22.
SA_CORE_API void SetForwardSpeed(VehiclePhysicsState& car, float speed);

// FREEZE_CAR_POSITION_AND_DONT_LOAD_COLLISION (0x0574, case 0x48DC3F): on sets bDontApplySpeed
// and bDisableCollisionForce (m_nPhysicalFlags |= 0x2004); off clears them and m_nFakePhysics
// (+0xB8). Returns whether the case, for a mission script, also sets
// m_bIsStaticWaitingForCollision (CWorld::Remove, m_nFlags |= 0x40000, CWorld::Add): on and a
// mission script. The host keeps that flag itself.
SA_CORE_API bool FreezePosition(VehiclePhysicsState& car, bool on, bool missionScript);

// TURN_CAR_TO_FACE_COORD (0x039F, case 0x4844B8): the heading (radians) CPlaceable::SetHeading
// gets: GetATanOfXY(position.x - x, position.y - y) + pi/2 (0x858FE4), less 2pi (0x858CBC) when it
// is above it. The case then calls SetHeading (0x43E0C0), which keeps the position.
SA_CORE_API float TurnToFaceCoordHeading(const Vector3& position, float x, float y);

// CWorld::ProcessVerticalLine over the buildings only (0x5674E0 with bBuildings alone), from
// origin to z = toZ: on a hit, the collision point's z and its m_nLightingB.
using VerticalLine = std::function<bool(const Vector3& origin, float toZ, float& hitZ, std::uint8_t& lighting)>;

// CAutomobile::Teleport (0x6A9CA0) without the rotation reset (SetCoordsOfScriptCar passes
// false): the position, the move and turn speeds cleared and CAutomobile::ResetSuspension
// (0x6A2AE0): compression 1, m_fWheelCounts, m_fWheelRotation and m_wheelState 0.
SA_CORE_API void TeleportAutomobile(VehiclePhysicsState& car, const Vector3& destination);

// CAutomobile::PlaceOnRoadProperly (0x6AF420): the ground under the points
// lines[0].start.y ahead of the centre and lines[3].start.y behind it (each the nearer of a
// line 5 m up and one 5 m down; up first, the down hit taken when there was no up hit or it is
// strictly nearer), the front and rear heights above the road added, the matrix laid from rear
// to front (right flat, forward normalised, up = right x forward) and the centre at
// (front * rearLength + rear * frontLength) * (1 / length). The ground's lighting goes to
// frontLighting/rearLighting (m_FrontCollPoly / m_RearCollPoly, +0x544 / +0x570) when the
// end found ground. m_pEntityWeAreOn and the tunnel flags are not kept by the port. A plane's
// m_planeCreationHeading is not set (planes are not created by scripts here).
struct PlaceOnRoadResult {
    bool frontFound{}, rearFound{};
    std::uint8_t frontLighting{}, rearLighting{};
};
SA_CORE_API PlaceOnRoadResult PlaceAutomobileOnRoadProperly(VehiclePhysicsState& car, const VerticalLine& line);

} // namespace sa::scriptcar
