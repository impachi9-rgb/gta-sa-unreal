#pragma once

// A traffic car "on rails" (STATUS_SIMPLE): CCarCtrl::UpdateCarOnRails and what it calls, from the
// gta_sa.exe 1.0 US disassembly in its operation order. The car does not run its physics: it is
// put on the curve between the lane points of its two links (CCurves), its speed follows the
// traffic and the lights at once, and the road under its two ends gives its height and pitch.
// docs/notes/traffic-collide.ru.md.

#include "CarAI.h"
#include "CollisionWorld.h"
#include "SaCoreExport.h"

#include <array>
#include <cstdint>

namespace sa {

// CCollision::IsStoredPolyStillValidVerticalLine (0x414D70): the vertical line from `origin` down
// (or up) to z = endZ still crosses the stored triangle; `point` is where. A miss clears the
// stored triangle.
SA_CORE_API bool IsStoredPolyStillValidVerticalLine(const Vector3& origin, float endZ, Vector3& point,
                                                    StoredCollPoly& poly);

// The CVehicle fields CCarCtrl::UpdateCarOnRails reads and writes besides its CAutoPilot.
struct RailsCar {
    std::int32_t id{};
    std::int32_t model{};
    std::uint16_t entitySeed{};                // CEntity::m_nRandomSeed (+0x20)
    bool bmx{};                                // m_nVehicleSubType 10: 1.458 m further out
    Vector3 boxMin{}, boxMax{};                // the model's bounding box
    float heightAboveRoad{};                   // GetHeightAboveRoad()
    Matrix matrix;
    Vector3 moveSpeed{};
    float frontHeight{}, rearHeight{};         // +0x4E4, +0x4E8: the road under the two ends
    StoredCollPoly frontPoly, rearPoly;        // +0x51C, +0x548
    std::int32_t entityWeAreOn{-1};            // +0x48C
    float steerAngle{};                        // +0x494, for the front wheels
    std::array<std::uint8_t, 4> collisionLighting{0x48, 0x48, 0x48, 0x48}; // +0x574
};

class SA_CORE_API CarRails {
public:
    // CAutoPilot::ModifySpeed (0x41B980): the speed on rails (at least 0.01), with the time on
    // the current curve rescaled so that the car keeps its place on it.
    static void ModifySpeed(const PathFind& paths, AutoPilot& pilot, float target, std::uint32_t timeInMs);
    // The time (ms) the curve between the lane points of the two links takes at the speed on
    // rails: CCurves::CalcSpeedScaleFactor x 1000 / speed, truncated (0x41BC2F, 0x42EC4A).
    static std::int32_t CurveTime(const PathFind& paths, const AutoPilot& pilot);
    // CCarCtrl::SlowCarOnRailsDownForTrafficAndLights (0x434790).
    static void SlowCarOnRailsDownForTrafficAndLights(const PathFind& paths, const RailsCar& car, AutoPilot& pilot,
                                                      const CarAIInputs& inputs);
    // CCarCtrl::DragCarToPoint (0x42EC90): the front of the car goes to `target` (x, y), its
    // rear follows at the car's length, and the road found under both gives z and the pitch.
    static void DragCarToPoint(CollisionWorld& world, RailsCar& car, AutoPilot& pilot, const Vector3& target);
    // The part of CCarCtrl::GenerateOneRandomCar that puts a new car on its curve
    // (0x430C80..0x4315CB). `creationPoint` is GenerateCarCreationCoors' point on the line
    // between the two nodes and `fraction` its place between them. A car beyond the point of
    // the link ahead takes its next node first (PickNextNodeRandomly); how far it is along the
    // curve between the points of its two links follows from the lengths along the nodes; the
    // speed class of the node ahead gives its speed on rails; then the time of the curve, the
    // time it entered it, and the point and the speed (m/s) of the curve there. False when a
    // link of the car is not loaded.
    static bool PlaceNewCar(const PathFind& paths, const Vector3& creationPoint, float fraction, std::int32_t model,
                            bool bmx, AutoPilot& pilot, std::uint32_t timeInMs, CrtRandom& random, Vector3& point,
                            Vector3& speed);
    // CCarCtrl::UpdateCarOnRails (0x436540). When the node step put the car under real physics
    // (pilot.onRails cleared) the car is left where it was.
    static void UpdateCarOnRails(const PathFind& paths, CollisionWorld& world, RailsCar& car, AutoPilot& pilot,
                                 const CarAIInputs& inputs, CrtRandom& random);
};

}
