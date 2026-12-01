#pragma once

// CAutoPilot and the cruising part of CCarCtrl's AI: the next node at a junction, steering
// along the lanes of the car path links, the speed for corners, traffic ahead and lights.
// docs/notes/traffic-ai.ru.md.

#include "PathFind.h"
#include "SaCoreExport.h"
#include "TimeCycle.h"
#include "Weather.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace sa {

// A CCarPathLinkAddress: area << 10 | index into that area's navigation nodes.
using NaviAddress = std::uint16_t;
constexpr NaviAddress kNoNavi = 0xFFFF;

// eCarDrivingStyle.
enum class DrivingStyle : std::uint8_t {
    StopForCars, SlowDownForCars, AvoidCars, PloughThrough, StopForCarsIgnoreLights,
    AvoidCarsObeyLights, AvoidCarsStopForPedsObeyLights
};

// CAutoPilot (CVehicle + 0x390) as cruising reads and writes it.
struct AutoPilot {
    PathNodeAddress currentNode;      // 0x390: the node last reached
    PathNodeAddress nextNode;         // 0x394: the node driven to
    PathNodeAddress previousNode;     // 0x398
    NaviAddress currentNavi{kNoNavi}; // 0x3A4: the link point steered at
    NaviAddress nextNavi{kNoNavi};    // 0x3A6
    NaviAddress previousNavi{kNoNavi};// 0x3A8
    std::int8_t previousDirection{1}, currentDirection{1}, nextDirection{1}; // 0x3B4..0x3B6
    std::int8_t currentLane{}, nextLane{};                                   // 0x3B7, 0x3B8
    DrivingStyle drivingStyle{DrivingStyle::StopForCars};                    // 0x3B9
    std::uint8_t mission{1};                                                 // 0x3BA, MISSION_CRUISE
    std::uint8_t tempAction{};                                               // 0x3BB
    std::uint32_t tempActionTime{};                                          // 0x3BC
    std::uint32_t timeToStartMission{};                                      // 0x3AC
    std::uint32_t timeSwitchedToRealPhysics{};                               // 0x3B0
    std::uint8_t cruiseSpeed{};                                              // 0x3D0
    float speedMultiplier{1.0f};                                             // 0x3D4
    bool stayInFastLane{}, stayInSlowLane{};                                 // 0x3DB bits 3, 4
    // 0x3DB bits 0, 1: the car slows down for a car or a ped ahead this step (CarHorn.h).
    bool honkAtCar{}, honkAtPed{};
    std::uint8_t laneChangeCounter{};                                        // 0x3E0
    // On rails (m_nStatus STATUS_SIMPLE, CarRails.h) rather than under real physics, and the
    // fields only a car on rails uses.
    bool onRails{};
    std::uint32_t timeEnteredCurve{};                                        // 0x39C
    std::uint32_t timeToSpendOnCurve{};                                      // 0x3A0
    float speed{};                                                           // 0x3C8: m/s along the curve
    float maxTrafficSpeed{};                                                 // 0x3CC
    std::uint8_t dragCounter{};                                              // 0x3E1: steps without a road found
    // The fields the script's missions use (CarAIMission.h).
    bool cantGoAgainstTraffic{};                                             // 0x3DB bit 6
    std::uint8_t straightLineDistance{20};                                   // 0x3DD
    std::uint8_t carFollowDistance{};                                        // 0x3DE
    Vector3 destination{};                                                   // 0x3EC
    std::array<PathNodeAddress, 8> pathFindNodes{};                          // 0x3F8
    std::uint16_t pathFindNodesCount{};                                      // 0x418
    std::int32_t targetCar{-1};                                              // 0x41C: the host's handle
};

// What the AI reads of a car: its matrix, speed, collision box and model.
struct CarAIState {
    std::int32_t id{};
    std::int32_t model{};
    Vector3 position{}, forward{0.f, 1.f, 0.f}, moveSpeed{};
    Vector3 boxMin{}, boxMax{};
    bool physics{true};               // STATUS_PHYSICS (false: on rails)
    std::uint16_t randomSeed{};       // CVehicle + 0x45E (0: no srand)
};

// Another vehicle in the repeat sectors around a car.
struct TrafficCar {
    std::int32_t id{};
    Vector3 position{}, forward{0.f, 1.f, 0.f}, moveSpeed{};
    Vector3 boxMin{}, boxMax{};
    bool usesCollision{true};
    // CEntity::m_nType == ENTITY_TYPE_VEHICLE (+0x36 & 7 == 2), the test of the nose-to-nose
    // rule (0x42D408). Every entry of a sector's vehicle list is one, whatever its status: a car
    // on rails, a mission car or a car played back from a recording.
    bool isVehicle{true};
    std::uint32_t timeSwitchedToRealPhysics{};
    bool playerVehicle{};
    // CEntity::GetBoundCentre (0x534250): the centre of the model's bounding sphere in the
    // world, which SlowCarDownForCarsSectorList tests against the box around the car. Without
    // it the middle of the bounding box along the car stands in.
    std::optional<Vector3> boundCentre;
};

struct VehiclePhysicsState;

// Any vehicle as the traffic AI sees it in the sector lists (SlowCarDownForCarsSectorList,
// 0x432420, takes every vehicle there but itself with bUsesCollision, whatever its status):
// traffic, the player's vehicle, mission cars driven by their tasks and cars played back from a
// recording alike. `lastMoved` is its CAutoPilot +0x3B0 (see NoteVehicleProgress); the bound
// centre is the collision sphere's centre in the world (CEntity::GetBoundCentre, 0x534250).
SA_CORE_API TrafficCar TrafficCarFromVehicle(const VehiclePhysicsState& state, std::int32_t id,
                                             std::uint32_t lastMoved, bool playerVehicle);

// The progress rule of CCarAI::UpdateCarAI (0x41FADB) for a vehicle whose CAutoPilot the port
// keeps nowhere else (a script car): while it moves faster than 0.05 a frame in the plane, the
// time it last made progress is now.
SA_CORE_API void NoteVehicleProgress(const Vector3& moveSpeed, std::uint32_t& lastMoved, std::uint32_t timeInMs);

struct TrafficPed {
    Vector3 position{};
};

struct CarAIControls {
    float steerAngle{};               // CVehicle::m_fSteerAngle (radians)
    float gasPedal{}, brakePedal{};
    bool handbrake{};
};

struct CarAIInputs {
    std::uint32_t timeInMs{};
    bool greenLights{};               // CCheat::m_aCheatsActive[30] (0x96914E), GreenLights
    std::uint32_t frameCounter{};     // CTimer::m_FrameCounter
    float timeStep{1.0f};             // CTimer::ms_fTimeStep
    std::span<const TrafficCar> cars;
    std::span<const TrafficPed> peds;
    // What the missions a script gives (CarAIMission.h) read besides: the target vehicle, the
    // player, the traffic weaving, a BMX's pedalling. nullptr: missions other than cruising stop.
    const struct CarMissionInputs* mission{};
};

// CCarPathLink::m_nTrafficLightState etc. of a navigation node.
inline unsigned TrafficLightState(const PathNavigationNode& n) { return n.flags & 3; }
inline bool TrafficLightDirection(const PathNavigationNode& n) { return (n.lanes & 0x40) != 0; }

// CTrafficLights::LightForCars1/2 (0x49D2D0, 0x49D310; bodies 0x156E5B0, 0x15620D0): 0 green,
// 1 amber, 2 red. Both return green first when CGameLogic::LaRiotsActiveHere (riots are not
// ported: false) or the GreenLights cheat flag 0x96914E is set.
SA_CORE_API unsigned LightForCars1(std::uint32_t timeInMs, bool greenLights = false);
SA_CORE_API unsigned LightForCars2(std::uint32_t timeInMs, bool greenLights = false);

class SA_CORE_API CarAI {
public:
    static const PathNavigationNode* Navigation(const PathFind& paths, NaviAddress address);
    // The navigation node of the link from `from` to `to`, or kNoNavi.
    static NaviAddress NaviBetween(const PathFind& paths, PathNodeAddress from, PathNodeAddress to);

    // CCarCtrl::FindPathDirection (0x422090): 1 straight on, 2 right, 4 left (0 no nodes);
    // `sharp` is set for a turn of more than ~107 degrees.
    static int FindPathDirection(const PathFind& paths, PathNodeAddress previous, PathNodeAddress current,
                                 PathNodeAddress next, bool& sharp);
    // CCarCtrl::IsThisAnAppropriateNode (0x42DAB0) for a randomly created car.
    static bool IsThisAnAppropriateNode(const PathFind& paths, const CarAIState& car, PathNodeAddress previous,
                                        PathNodeAddress current, PathNodeAddress next, bool noLanesThisWay);
    // CCarCtrl::PickNextNodeRandomly (0x42DE80) for a car under real physics.
    static void PickNextNodeRandomly(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                     std::uint32_t timeInMs, CrtRandom& random);
    // The lane point of a link: CCarPathLink position plus (OneWayLaneOffset + lane) x 5.4 m
    // to the right of the direction of travel (sign x link direction); bikes 1.458 m more.
    static Vector3 LanePoint(const PathNavigationNode& navi, std::int8_t sign, std::int8_t lane, bool bike);

    // CTrafficLights::ShouldCarStopForLight (0x49D610, bUnkn false).
    static bool ShouldCarStopForLight(const PathFind& paths, const CarAIState& car, const AutoPilot& pilot,
                                      std::uint32_t timeInMs, bool greenLights = false);
    // CCarCtrl::FindMaxSteerAngle (0x427FE0).
    static float FindMaxSteerAngle(const Vector3& moveSpeed);
    // CCarCtrl::FindSpeedMultiplier (0x4224E0).
    static float FindSpeedMultiplier(float angleChange, float minAngle, float maxAngle, float minMultiplier);
    // CCarCtrl::TestCollisionBetween2MovingRects (0x425B30): the time (0..1 s, 1 none) at
    // which a front corner of `first`, moving at `relativeVelocity` (m/s) with respect to
    // `second`, enters the box of `second`.
    static float TestCollisionBetween2MovingRects(const Vector3& firstPosition, const Vector3& firstForward,
                                                  const Vector3& firstBoxMax, const Vector3& secondPosition,
                                                  const Vector3& secondForward, const Vector3& secondBoxMin,
                                                  const Vector3& secondBoxMax, float relativeX, float relativeY);
    // CCarCtrl::TestCollisionBetween2MovingRects_OnlyFrontBumper (0x425F70): the time (0..1 s, 1
    // none) at which one of the four corners of `first`, moving at `relativeVelocity` with
    // respect to `second`, comes through the front bumper of `second` from ahead of it.
    static float TestCollisionBetween2MovingRectsOnlyFrontBumper(const Vector3& firstPosition,
                                                                 const Vector3& firstForward,
                                                                 const Vector3& firstBoxMin,
                                                                 const Vector3& firstBoxMax,
                                                                 const Vector3& secondPosition,
                                                                 const Vector3& secondForward,
                                                                 const Vector3& secondBoxMax, float relativeX,
                                                                 float relativeY);
    // CCarCtrl::SlowCarDownForOtherCar (0x42D0E0). When the nose-to-nose rule starts a car on
    // rails (STATUS_SIMPLE) avoiding, it first goes under real physics (0x42D4C1).
    static void SlowCarDownForOtherCar(const TrafficCar& other, const CarAIState& car, AutoPilot& pilot,
                                       float& maxSpeed, float cruise, std::uint32_t timeInMs);
    // CCarCtrl::FindMaximumSpeedForThisCarInTraffic (0x434400) over the inputs' cars and peds.
    static float FindMaximumSpeedForThisCarInTraffic(const CarAIState& car, AutoPilot& pilot,
                                                      const CarAIInputs& inputs);
    // CCarCtrl::SteerAICarWithPhysicsFollowPath (0x434900) for MISSION_CRUISE.
    static CarAIControls SteerAICarWithPhysicsFollowPath(const PathFind& paths, const CarAIState& car,
                                                         AutoPilot& pilot, const CarAIInputs& inputs,
                                                         CrtRandom& random);
    // CCarCtrl::SwitchVehicleToRealPhysics (0x423FC0): off the rails (STATUS_PHYSICS), no
    // temporary action, the mission starts in 2 s.
    static void SwitchVehicleToRealPhysics(AutoPilot& pilot, std::uint32_t timeInMs);
    // The part of CCarAI::UpdateCarAI (0x41FADB) every driven car runs before its mission: while
    // it moves faster than 0.05 a frame in the plane, the times it last made progress (CAutoPilot
    // +0x3AC and +0x3B0) are now. The head-on rule of SlowCarDownForOtherCar (15 s) and the
    // removal of stuck cars (CarCtrl::StuckCarIsRemoved, 5 s) count from them.
    static void UpdateCarAI(const CarAIState& car, AutoPilot& pilot, std::uint32_t timeInMs);
    // CCarCtrl::SteerAICarWithPhysics (0x437C20) without temporary actions other than the
    // timed wait (TEMPACT_WAIT): the mission's controls.
    static CarAIControls SteerAICarWithPhysics(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                               const CarAIInputs& inputs, CrtRandom& random);
};

}
