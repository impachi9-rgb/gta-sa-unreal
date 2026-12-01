#pragma once

// The mission part of CCarCtrl's AI that a script's driving tasks set: steering straight at a
// target point (SteerAICarWithPhysicsHeadingForTarget) and what builds on it. Read in the
// gta_sa.exe 1.0 US disassembly (gta-reversed has not decompiled these functions).
// docs/notes/car-ai-missions.ru.md.

#include "CarAI.h"
#include "Collision.h"
#include "SaCoreExport.h"

#include <functional>
#include <optional>

namespace sa {

// CCarCtrl::FindAngleToWeaveThroughTraffic (0x4325C0), which SteerAICarWithPhysicsHeadingForTarget
// calls for driving styles 2, 5 and 6 with the angle to the target and the car's heading (the
// last argument is 1.0f there): the angle to steer at instead. The port's traffic avoidance
// provides it; an empty function steers straight at the target (the exe's answer when nothing is
// in the way).
using WeaveThroughTraffic = std::function<float(float angleToTarget, float heading)>;

// The vehicle CAutoPilot::m_TargetEntity (+0x41C) points at, as the missions read it.
struct CarMissionTarget {
    Matrix matrix;                    // its CMatrix
    Vector3 moveSpeed{};
    Vector3 boxMax{};                 // its model's CColModel bounding box maximum
};

struct CarMissionInputs {
    WeaveThroughTraffic weave;
    float* bmxControlPedaling{};      // CBmx::m_fControlPedaling of a BMX, else nullptr
    Vector3 playerPosition{};         // CWorld::FindPlayerCoors
    bool lawEnforcer{};               // CVehicle::bIsLawEnforcer (+0x428 bit 0)
    // AutoPilot::targetCar to the vehicle; empty or nullopt: gone.
    std::function<std::optional<CarMissionTarget>(std::int32_t)> target;
    // Set to the mission when the dispatch reached one the port does not steer (it stops).
    std::uint8_t* unportedMission{};
    // What the police chase missions (3, 5, 6; CarAIPoliceChase.cpp) read besides.
    const CarMissionTarget* playerVehicle{};  // CWorld::FindPlayerVehicle(-1, false); nullptr on foot
    Vector3 playerSpeed{};            // CWorld::FindPlayerSpeed: the vehicle's or the ped's
    std::uint8_t randomSeed{};        // the car's CEntity::m_nRandomSeed (+0x20), low byte
    std::uint16_t* blockStopTimer{};  // CVehicle +0x4DC, counted while the player's car stands
    bool driverOnTask0x451{};         // the driver's active task is type 1105 (mission 19)
    bool* tellOccupantsToLeave{};     // set when the exe calls CCarAI::TellOccupantsToLeaveCar
    bool* sayChaseLine{};             // set when a random passenger of the player's car says 0x26
    // CWeather::WeatherRegion (0xC81314) where the car drives: in the countryside (0) and the
    // desert (4) PickNextNodeToChaseCar searches only 50 m around the target and gives up on a
    // route three times longer than the straight line.
    std::int16_t weatherRegion{};
};

class SA_CORE_API CarAIMission {
public:
    // CAutoPilot::CAutoPilot (0x6D5E20) as a vehicle the script creates gets it: no mission,
    // style 0, cruise speed 10 (m_speed 10), straight-line distance 20, follow distance 10, the
    // mission times now.
    static AutoPilot NewAutoPilot(std::uint32_t timeInMs);
    // The start of CCarCtrl::SteerAICarWithPhysics (0x437C68): a mission after a target vehicle
    // that is gone (m_TargetEntity null) becomes MISSION_NONE, HELI_FOLLOW_ENTITY (39)
    // becomes HELI_FLY_AWAY_FROM_PLAYER (42).
    static void ClearMissionWithoutTarget(AutoPilot& pilot, const CarAIInputs& inputs);
    // CAutoPilot::RemoveOnePathNode (0x41B950): the route's first node goes.
    static void RemoveOnePathNode(AutoPilot& pilot);
    // CCarCtrl::PickNextNodeToFollowPath (0x427740): the next node of the route to
    // AutoPilot::destination, searched (CPathFind::DoPathSearch, 8 nodes) when none is left.
    // True when the route has ended (no node to go to).
    static bool PickNextNodeToFollowPath(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                         std::uint32_t timeInMs, CrtRandom& random);
    // CCarCtrl::PickNextNodeToChaseCar (0x426EF0): the next node towards `target` (CPathFind::
    // DoPathSearch, 2 nodes from the node driven to), else the link of that node pointing closest
    // to the direction from the car to the target; the node shift, the lane change now and then
    // (not for missions 2, 4, 15, 17, 43, 52, 54, 61), the lane limits. True when the car should
    // head straight for the target instead: no route in the countryside or desert
    // (`weatherRegion` 0 or 4) or one three times longer than the distance, or nodes not loaded
    // (CCarCtrl::StopCarIfNodesAreInvalid, 0x422590). `bmx`: CVehicle +0x594 is 10 (the slow lane).
    static bool PickNextNodeToChaseCar(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                       const Vector3& target, std::int16_t weatherRegion, bool bmx,
                                       CrtRandom& random);
    // CCarCtrl::PickNextNodeAccordingStrategy (0x432B10) and what SteerAICarWithPhysicsFollowPath
    // does with its answer (0x434CBA, table 0x4357C0): GOTOCOORDINATES (8) and _ACCURATE (12)
    // follow their route and, at its end, become 9 and 13 and steer straight at the destination
    // (those controls are returned). The chases pick the node towards the player (2, 4, 43) or
    // the target vehicle (15, 17, 52, 54, 61, 65..68) and, where it says to head straight, become
    // 3, 5, 44, 16, 18 and 29..32 and steer at it (52, 54 and 61 keep following the road). Every
    // other mission picks randomly; a chase without its target picks randomly and sets
    // unportedMission.
    static std::optional<CarAIControls> PickNextNodeAccordingStrategy(const PathFind& paths, const CarAIState& car,
                                                                     AutoPilot& pilot, const CarAIInputs& inputs,
                                                                     CrtRandom& random);
    // CCarCtrl::SteerAICarTowardsPointInEscort (0x4336D0): towards the point (offsetX, offsetY)
    // in the target's frame, a frame of its speed and 3 m of its heading ahead; the speed from
    // how far ahead of the car the point lies. FindAngleToWeaveThroughTraffic runs whatever the
    // driving style.
    static CarAIControls SteerAICarTowardsPointInEscort(const CarAIState& car, const CarMissionTarget& target,
                                                        float offsetX, float offsetY,
                                                        const WeaveThroughTraffic& weave = {});

    // The road system (CarAIMissionRoad.cpp).
    // CPathFind::FindNodeClosestToCoorsFavourDirection (0x44FCE0) over the 64 streamed areas (the
    // exe also walks the 8 interior areas, which the port does not load).
    static PathNodeAddress FindNodeClosestToCoorsFavourDirection(const PathFind& paths, const Vector3& point,
                                                                 PathType type, float directionX, float directionY);
    // CPathFind::RemoveBadStartNode (0x44E4F0) on the autopilot's route: the first node goes when
    // the point lies between the first two.
    static void RemoveBadStartNode(const PathFind& paths, const Vector3& point, AutoPilot& pilot);
    // CCarCtrl::FindLinksToGoWithTheseNodes (0x42B470): the links of the current and the next
    // node, the current one the link of the current node nearest the car.
    static void FindLinksToGoWithTheseNodes(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                            CrtRandom& random);
    // CCarCtrl::JoinCarWithRoadSystem (0x42F5A0): the nearest node favouring the heading and its
    // nearest neighbour, ordered by the heading.
    static void JoinCarWithRoadSystem(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                      CrtRandom& random);
    // CCarCtrl::JoinCarWithRoadSystemGotoCoors (0x42F870, read through its obfuscated part with
    // tools/exe_trace_car_call.py): the destination, a route of 8 nodes and the first two as the
    // current and the next; true (head straight there) when the route has fewer than 2 nodes.
    static bool JoinCarWithRoadSystemGotoCoors(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                               const Vector3& point, bool waterPath, CrtRandom& random);
    // CCarAI::GetCarToGoToCoors (0x41CE30), _Accurate (0x41D0E0) and _StraightLine (0x41CFB0):
    // the mission to the point unless the car already drives there; the distance in the plane.
    static float GetCarToGoToCoors(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                   const Vector3& point, DrivingStyle style, bool setCruiseSpeed,
                                   std::uint32_t timeInMs, CrtRandom& random);
    static float GetCarToGoToCoorsAccurate(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                           const Vector3& point, DrivingStyle style, bool setCruiseSpeed,
                                           std::uint32_t timeInMs, CrtRandom& random);
    static float GetCarToGoToCoorsStraightLine(const CarAIState& car, AutoPilot& pilot, const Vector3& point,
                                               DrivingStyle style, bool setCruiseSpeed, std::uint32_t timeInMs);
    // The mission changes of CCarAI::UpdateCarAI (0x41DA30) for the script's missions, run before
    // the progress rule (CarAI::UpdateCarAI): 8 / 12 become straight-line within
    // straightLineDistance, 9 / 13 stop at the destination (3 m / 1 m) and rejoin the roads every
    // 8th frame beyond it + 5 m; the escorts (29..32) switch to their far-away forms (65..68)
    // beyond straightLineDistance + 5 m of the player and back within it; an abandoned or wrecked
    // car (status 4, 5) loses its mission and its cruise speed. `status` is CEntity::m_nStatus.
    static void UpdateCarAIMission(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                   const CarAIInputs& inputs, std::uint8_t status, CrtRandom& random);
    // CCarCtrl::SteerAICarWithPhysics_OnlyMission (0x436A90) for the missions CarAI does not
    // steer itself (CarAI::SteerAICarWithPhysics calls it for them).
    static CarAIControls SteerAICarWithPhysicsOnlyMission(const PathFind& paths, const CarAIState& car,
                                                          AutoPilot& pilot, const CarAIInputs& inputs,
                                                          CrtRandom& random);
    // The police chase (CarAIPoliceChase.cpp). RAMPLAYER_CLOSE (3, 0x436ABF): at the player's
    // car from its side or with a seed offset, ahead by its speed when facing the other way, a
    // swerve when close; on foot straight at the player.
    static CarAIControls SteerRamPlayerClose(const CarAIState& car, AutoPilot& pilot, const CarAIInputs& inputs);
    // CCarCtrl::SteerAICarWithPhysicsTryingToBlockTarget (0x4335E0): ahead of the target by 60
    // frames of its speed (at most 0.13 per frame), style 2; within 5 m BLOCKPLAYER_CLOSE (5)
    // becomes HANDBRAKESTOP (6), BLOCKCAR_CLOSE (18) becomes 19.
    static CarAIControls SteerAICarWithPhysicsTryingToBlockTarget(const CarAIState& car, AutoPilot& pilot,
                                                                  float targetX, float targetY, float speedX,
                                                                  float speedY, const WeaveThroughTraffic& weave = {});
    // CCarCtrl::SteerAICarWithPhysicsTryingToBlockTarget_Stop (0x428990): full brake and the
    // handbrake; beyond 10 m back to 5 / 18; a police car next to a car that stands for 2.5 s
    // (or is upside down, or no car) sends its occupants out and loses its mission.
    static CarAIControls SteerAICarWithPhysicsTryingToBlockTargetStop(const CarAIState& car, AutoPilot& pilot,
                                                                      float targetX, float targetY, float speedX,
                                                                      float speedY, const CarAIInputs& inputs);
    // CCarCtrl::SteerAICarWithPhysicsHeadingForTarget (0x433280): the wheel towards (targetX,
    // targetY) within FindMaxSteerAngle, the handbrake when moving faster than 0.3 and more than
    // 0.7 rad off, the speed the cruise speed times FindSpeedMultiplier(angle, 0.4, 1.2, 0.4);
    // gas 0.1 per m/s short (full at 25 m/s and above), brake 0.05 per m/s over up to 0.5.
    // `bmxControlPedaling` is CBmx::m_fControlPedaling (+0x818) of a BMX (vehicle type 10), else
    // nullptr: a BMX more than 3 m/s short of its speed pedals at 10 when it was not pedalling.
    static CarAIControls SteerAICarWithPhysicsHeadingForTarget(const CarAIState& car, const AutoPilot& pilot,
                                                               float targetX, float targetY,
                                                               const WeaveThroughTraffic& weave = {},
                                                               float* bmxControlPedaling = nullptr);
};

}
