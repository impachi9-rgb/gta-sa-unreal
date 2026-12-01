// The mission steering of CCarCtrl read in the gta_sa.exe 1.0 US disassembly (x87 at 24-bit
// precision, so each operation rounds to float): SteerAICarWithPhysicsHeadingForTarget (0x433280),
// SteerAICarWithPhysics_OnlyMission (0x436A90), PickNextNodeAccordingStrategy (0x432B10),
// PickNextNodeToFollowPath (0x427740) and PickNextNodeToChaseCar (0x426EF0).
#include "CarAIMission.h"
#include "CarAIInternal.h"
#include "CarRails.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace sa {

using car_ai_detail::GetATanOfXY;
using car_ai_detail::GetATanOfXYWide;
using car_ai_detail::kPi;
using car_ai_detail::kTwoPi;

AutoPilot CarAIMission::NewAutoPilot(std::uint32_t timeInMs) {
    AutoPilot pilot;
    pilot.currentDirection = 1;
    pilot.nextDirection = 1;
    pilot.drivingStyle = DrivingStyle::StopForCars;
    pilot.mission = 0;
    pilot.cruiseSpeed = 10;
    pilot.speed = 10.0f;
    pilot.straightLineDistance = 20;
    pilot.carFollowDistance = 10;
    pilot.timeToStartMission = timeInMs;
    pilot.timeSwitchedToRealPhysics = timeInMs;
    return pilot;
}

CarAIControls CarAIMission::SteerAICarWithPhysicsHeadingForTarget(const CarAIState& car, const AutoPilot& pilot,
                                                                  float targetX, float targetY,
                                                                  const WeaveThroughTraffic& weave,
                                                                  float* bmxControlPedaling) {
    CarAIControls out;
    out.handbrake = false;
    // The forward vector flattened (0x433290); a vertical car keeps x 1 and its own y.
    float fx = car.forward.x, fy = car.forward.y;
    const float length = std::sqrt(fy * fy + fx * fx);
    if (length == 0.0f) {
        fx = 1.0f;
    } else {
        const float inverse = 1.0f / length;
        fx = inverse * fx;
        fy = inverse * fy;
    }
    float angleToTarget = GetATanOfXY(targetX - car.position.x, targetY - car.position.y);
    const float heading = GetATanOfXY(fx, fy);
    const auto style = pilot.drivingStyle;
    if ((style == DrivingStyle::AvoidCars || style == DrivingStyle::AvoidCarsObeyLights ||
         style == DrivingStyle::AvoidCarsStopForPedsObeyLights) &&
        weave) {
        angleToTarget = weave(angleToTarget, heading);
    }
    float steer = angleToTarget - heading;
    while (steer < -kPi) {
        steer = steer + kTwoPi;
    }
    while (steer > kPi) {
        steer = steer - kTwoPi;
    }
    // 0x4333B7: a car moving faster than 0.3 a frame more than 0.7 rad off pulls the handbrake.
    const Vector3& v = car.moveSpeed;
    if (std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) > 0.3f) {
        if ((steer < 0.0f ? -steer : steer) > 0.7f) {
            out.handbrake = true;
        }
    }
    const float maxSteer = CarAI::FindMaxSteerAngle(car.moveSpeed);
    if (steer < -maxSteer) {
        steer = -maxSteer;
    }
    if (steer > maxSteer) {
        steer = maxSteer;
    }
    // 0x43347E: the arc tangent comes back at full width and the difference rounds once.
    const float multiplier = CarAI::FindSpeedMultiplier(
        static_cast<float>(GetATanOfXYWide(targetX - car.position.x, targetY - car.position.y) - double{heading}), 0.4f,
        1.2f, 0.4f);
    // 0x43348D: |speed| summed z, y, x, in m/s.
    const float speed = std::sqrt(v.z * v.z + v.y * v.y + v.x * v.x) * 60.0f;
    const float difference = multiplier * static_cast<float>(pilot.cruiseSpeed) - speed;
    out.brakePedal = 0.0f;
    if (!(difference > 0.0f)) {
        const float brake = difference * std::bit_cast<float>(0xBD4CCCCDu); // -0.05
        out.gasPedal = 0.0f;
        out.brakePedal = 0.5f < brake ? 0.5f : brake;
        out.steerAngle = steer;
        return out;
    }
    if (speed < 25.0f) {
        const float gas = 0.1f * difference;
        out.gasPedal = 1.0f < gas ? 1.0f : gas;
    } else {
        out.gasPedal = 1.0f;
    }
    // 0x433545: a BMX well short of its speed starts pedalling.
    if (bmxControlPedaling && difference > 3.0f && *bmxControlPedaling <= 0.0f) {
        *bmxControlPedaling = 10.0f;
    }
    out.steerAngle = steer;
    return out;
}

void CarAIMission::RemoveOnePathNode(AutoPilot& pilot) {
    pilot.pathFindNodesCount = static_cast<std::uint16_t>(pilot.pathFindNodesCount - 1);
    const int count = static_cast<std::int16_t>(pilot.pathFindNodesCount);
    for (int i = 0; i < count && i + 1 < static_cast<int>(pilot.pathFindNodes.size()); ++i) {
        pilot.pathFindNodes[static_cast<std::size_t>(i)] = pilot.pathFindNodes[static_cast<std::size_t>(i) + 1];
    }
}

bool CarAIMission::PickNextNodeToFollowPath(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                            std::uint32_t timeInMs, CrtRandom& random) {
    if (car.randomSeed) {
        random.Seed(car.randomSeed);
    }
    const PathNodeAddress oldNext = pilot.nextNode;
    if (static_cast<std::int16_t>(pilot.pathFindNodesCount) < 1) {
        PathSearchInputs search;
        search.type = PathType::Vehicle;
        search.origin = car.position;
        search.originHint = pilot.nextNode;
        search.target = pilot.destination;
        search.maxNodes = 8;
        search.sameLaneOnly = pilot.cantGoAgainstTraffic;
        search.forbidden = {0xFFFF, 0};                  // the empty CNodeAddress at 0x8A5F44
        search.allowWaterTransitions = car.model == 539; // the Vortex
        const PathSearchResult route = paths.DoPathSearch(search);
        const std::size_t count = std::min<std::size_t>(route.nodes.size(), pilot.pathFindNodes.size());
        for (std::size_t i = 0; i < count; ++i) {
            pilot.pathFindNodes[i] = route.nodes[i];
        }
        pilot.pathFindNodesCount = static_cast<std::uint16_t>(count);
        if (count < 2) {
            return true;
        }
        // The route starts at the node driven to: it goes (the test is made twice).
        for (int i = 0; i < 2; ++i) {
            if (pilot.nextNode == pilot.pathFindNodes[0]) {
                RemoveOnePathNode(pilot);
            }
        }
        if (static_cast<std::int16_t>(pilot.pathFindNodesCount) < 1) {
            return true;
        }
    }
    pilot.nextNode = pilot.pathFindNodes[0];
    pilot.previousNode = pilot.currentNode;
    pilot.currentNode = oldNext;
    RemoveOnePathNode(pilot);
    pilot.previousNavi = pilot.currentNavi;
    pilot.previousDirection = pilot.currentDirection;
    pilot.currentDirection = pilot.nextDirection;
    pilot.timeEnteredCurve += pilot.timeToSpendOnCurve;
    pilot.currentNavi = pilot.nextNavi;
    pilot.currentLane = pilot.nextLane;
    pilot.nextNavi = CarAI::NaviBetween(paths, pilot.currentNode, pilot.nextNode);
    const PathNavigationNode* next = CarAI::Navigation(paths, pilot.nextNavi);
    int lanes = 1;
    // The address order the exe compares as one 32-bit value (area in the low word).
    const bool below = oldNext.area != pilot.nextNode.area ? oldNext.area < pilot.nextNode.area
                                                          : oldNext.node < pilot.nextNode.node;
    if (below) {
        pilot.nextDirection = -1;
        if (next) {
            lanes = (next->lanes >> 3) & 7;
        }
    } else {
        pilot.nextDirection = 1;
        if (next) {
            lanes = next->lanes & 7;
        }
    }
    // 0x427C67: on links whose points lie more than 16 m apart the lane changes now and then.
    const PathNavigationNode* current = CarAI::Navigation(paths, pilot.currentNavi);
    if (current && next) {
        const float dx = static_cast<float>(next->position[0]) * 0.125f - static_cast<float>(current->position[0]) * 0.125f;
        const float dy = static_cast<float>(next->position[1]) * 0.125f - static_cast<float>(current->position[1]) * 0.125f;
        if (dx * dx + dy * dy > 256.0f && (random.Next() & 0x600) == 0) {
            pilot.nextLane = static_cast<std::int8_t>(random.Next() < 0x3FFF ? pilot.nextLane + 1 : pilot.nextLane - 1);
        }
    }
    if (pilot.nextLane >= lanes - 1) {
        pilot.nextLane = static_cast<std::int8_t>(lanes - 1);
    }
    if (pilot.nextLane <= 0) {
        pilot.nextLane = 0;
    }
    if (pilot.stayInFastLane) {
        pilot.nextLane = 0;
    } else if (pilot.stayInSlowLane) {
        pilot.nextLane = static_cast<std::int8_t>(lanes - 1 < 0 ? 0 : lanes - 1);
    }
    // 0x427F50: the time of the new curve at the speed on rails, at least 10 ms (a car under
    // physics has no speed on rails, which makes it 10).
    if (current && next) {
        const std::int32_t time = CarRails::CurveTime(paths, pilot);
        pilot.timeToSpendOnCurve = static_cast<std::uint32_t>(time > 10 ? time : 10);
    }
    // 0x427F81: a node of type 2 (a parking place) ahead.
    const PathNodeAddress ahead = pilot.nextNode;
    if (ahead.IsValid() && ahead.area < 64 && paths.Areas()[ahead.area].loaded) {
        const PathNode* node = paths.GetPathNode(ahead);
        if (node && ((node->flags >> 20) & 15) == 2) {
            CarAI::SwitchVehicleToRealPhysics(pilot, timeInMs);
            pilot.mission = 0x2D;
        }
    }
    return false;
}

namespace {

// What CCarCtrl::StopCarIfNodesAreInvalid (0x422590, through the stub at 0x1567AD0) tests of an
// address: not 0xFFFF and its area loaded (the area of a link point is its top 6 bits).
bool AreaLoaded(const PathFind& paths, std::uint32_t area) {
    return area != 0xFFFF && area < 64 && paths.Areas()[area].loaded;
}

std::uint32_t NaviArea(NaviAddress address) {
    return address == kNoNavi ? 0xFFFFu : static_cast<std::uint32_t>(address >> 10);
}

}

bool CarAIMission::PickNextNodeToChaseCar(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                          const Vector3& target, std::int16_t weatherRegion, bool bmx,
                                          CrtRandom& random) {
    if (car.randomSeed) {
        random.Seed(car.randomSeed);
    }
    const PathNodeAddress oldCurrent = pilot.currentNode;
    const PathNodeAddress oldNext = pilot.nextNode;
    // The exe reads the node driven to without a test; the port stops the car without one.
    if (!AreaLoaded(paths, oldNext.area) || oldNext.node >= paths.Areas()[oldNext.area].nodes.size()) {
        return true;
    }
    const PathArea& area = paths.Areas()[oldNext.area];
    const PathNode& from = area.nodes[oldNext.node];
    const bool countryside = weatherRegion == 0 || weatherRegion == 4;
    // 0x426FB4: two nodes from the node driven to towards the target.
    PathSearchInputs search;
    search.type = PathType::Vehicle;
    search.origin = {static_cast<float>(from.position[0]) * 0.125f, static_cast<float>(from.position[1]) * 0.125f,
                     static_cast<float>(from.position[2]) * 0.125f};
    search.originHint = oldNext;
    search.target = target;
    search.maxNodes = 2;
    search.maxSearchDistance = countryside ? 50.0f : 999999.875f;
    search.forbidden = {0xFFFF, 0};                  // the empty CNodeAddress at 0x8A5F44
    search.allowWaterTransitions = car.model == 539; // the Vortex
    const PathSearchResult route = paths.DoPathSearch(search);
    const std::size_t count = std::min<std::size_t>(route.nodes.size(), 2);
    if (countryside) {
        // 0x427070: no route, or one three times longer than the distance in the plane.
        if (count == 0) {
            return true;
        }
        const float dx = target.x - car.position.x, dy = target.y - car.position.y;
        if (std::sqrt(dy * dy + dx * dx) * 3.0f < route.distance) {
            return true;
        }
    }
    const auto linkAt = [&](int index) {
        const std::size_t at = static_cast<std::size_t>(from.baseLink + index);
        return at < area.links.size() ? area.links[at] : PathNodeAddress{};
    };
    // The chosen node; the exe leaves its node word as the stack held it when no link qualifies.
    PathNodeAddress chosen{0xFFFF, 0xFFFF};
    int linkIndex = 0;
    bool routed = false;
    if (count == 1 || count == 2) {
        const PathNodeAddress* pick = route.nodes[0] != oldNext                ? &route.nodes[0]
                                      : count == 2 && route.nodes[1] != oldNext ? &route.nodes[1]
                                                                                : nullptr;
        if (pick) {
            // 0x4270F4: the link of the node driven to that leads there (searched without a bound).
            chosen = *pick;
            while (from.baseLink + linkIndex + 1 < static_cast<int>(area.links.size()) && linkAt(linkIndex) != chosen) {
                ++linkIndex;
            }
            routed = true;
        }
    }
    if (!routed) {
        // 0x42718E: the link closest in direction to the line from the car to the target; the
        // way back only when it is the one link; a tie goes to the later link.
        const float angleToTarget = GetATanOfXY(target.x - car.position.x, target.y - car.position.y);
        const int links = static_cast<int>(from.NumLinks());
        float best = 10.0f;
        for (int i = 0; i < links; ++i) {
            const PathNodeAddress link = linkAt(i);
            if (link == oldCurrent && links > 1) {
                continue;
            }
            if (!AreaLoaded(paths, link.area) || link.node >= paths.Areas()[link.area].nodes.size()) {
                continue;
            }
            const PathNode& other = paths.Areas()[link.area].nodes[link.node];
            const float ox = static_cast<float>(other.position[0]) * 0.125f;
            const float nx = static_cast<float>(from.position[0]) * 0.125f;
            const float oy = static_cast<float>(other.position[1]) * 0.125f;
            const float ny = static_cast<float>(from.position[1]) * 0.125f;
            float difference = static_cast<float>(GetATanOfXYWide(ox - nx, oy - ny) - double{angleToTarget});
            while (difference > kPi) {
                difference = difference - kTwoPi;
            }
            while (difference < -kPi) {
                difference = difference + kTwoPi;
            }
            if (difference < 0.0f) {
                difference = -difference;
            }
            if (difference <= best) {
                best = difference;
                chosen = link;
                linkIndex = i;
            }
        }
    }
    // 0x427356: the nodes and the links move on.
    pilot.previousNode = pilot.currentNode;
    pilot.currentNode = oldNext;
    pilot.nextNode = chosen;
    pilot.timeEnteredCurve += pilot.timeToSpendOnCurve;
    pilot.previousNavi = pilot.currentNavi;
    pilot.currentNavi = pilot.nextNavi;
    pilot.previousDirection = pilot.currentDirection;
    pilot.currentDirection = pilot.nextDirection;
    pilot.currentLane = pilot.nextLane;
    const std::size_t naviAt = static_cast<std::size_t>(from.baseLink + linkIndex);
    pilot.nextNavi = naviAt < area.navigationLinks.size() ? area.navigationLinks[naviAt] : kNoNavi;
    // CCarCtrl::StopCarIfNodesAreInvalid (0x422590): the two links and the two nodes loaded, else
    // the car heads straight for the target (its flag +0x3DC bit 0 is not ported).
    if (!AreaLoaded(paths, NaviArea(pilot.currentNavi)) || !AreaLoaded(paths, NaviArea(pilot.nextNavi)) ||
        !AreaLoaded(paths, pilot.currentNode.area) || !AreaLoaded(paths, pilot.nextNode.area)) {
        return true;
    }
    const PathNavigationNode* next = CarAI::Navigation(paths, pilot.nextNavi);
    const PathNavigationNode* current = CarAI::Navigation(paths, pilot.currentNavi);
    if (!next || !current) {
        return true;
    }
    // 0x427404: the direction by the order of the addresses (area in the low word).
    const bool below = oldNext.area != pilot.nextNode.area ? oldNext.area < pilot.nextNode.area
                                                          : oldNext.node < pilot.nextNode.node;
    int lanes;
    if (below) {
        pilot.nextDirection = -1;
        lanes = next->lanes & 7;
    } else {
        pilot.nextDirection = 1;
        lanes = (next->lanes >> 3) & 7;
    }
    // 0x427497: on links whose points lie more than 16 m apart the lane changes every 4 to 7
    // such links, except in the missions that ram or block.
    const float dx = static_cast<float>(next->position[0]) * 0.125f - static_cast<float>(current->position[0]) * 0.125f;
    const float dy = static_cast<float>(next->position[1]) * 0.125f - static_cast<float>(current->position[1]) * 0.125f;
    const std::uint8_t mission = pilot.mission;
    if (dx * dx + dy * dy > 256.0f && mission != 2 && mission != 4 && mission != 15 && mission != 52 &&
        mission != 17 && mission != 54 && mission != 43 && mission != 61) {
        pilot.laneChangeCounter = static_cast<std::uint8_t>(pilot.laneChangeCounter - 1);
        if (pilot.laneChangeCounter == 0) {
            pilot.laneChangeCounter = static_cast<std::uint8_t>((random.Next() & 3) + 4);
            pilot.nextLane = static_cast<std::int8_t>(random.Next() < 0x3FFF ? pilot.nextLane + 1 : pilot.nextLane - 1);
        }
    }
    if (pilot.nextLane >= lanes - 1) {
        pilot.nextLane = static_cast<std::int8_t>(lanes - 1);
    }
    if (pilot.nextLane <= 0) {
        pilot.nextLane = 0;
    }
    if (pilot.stayInFastLane) {
        pilot.nextLane = 0;
    } else if (pilot.stayInSlowLane || bmx) {
        pilot.nextLane = static_cast<std::int8_t>(lanes - 1 < 0 ? 0 : lanes - 1);
    }
    // 0x427704: CCarPathLink::OneWayLaneOffset (0x44DB00) of both links, the answers dropped.
    return false;
}

std::optional<CarAIControls> CarAIMission::PickNextNodeAccordingStrategy(const PathFind& paths, const CarAIState& car,
                                                                        AutoPilot& pilot, const CarAIInputs& in,
                                                                        CrtRandom& random) {
    const CarMissionInputs* m = in.mission;
    const auto heading = [&](float x, float y) {
        return SteerAICarWithPhysicsHeadingForTarget(car, pilot, x, y, m ? m->weave : WeaveThroughTraffic{},
                                                     m ? m->bmxControlPedaling : nullptr);
    };
    // CVehicle +0x594 == VEHICLE_TYPE_BMX: the inputs carry m_fControlPedaling for a BMX only.
    const bool bmx = m && m->bmxControlPedaling;
    switch (pilot.mission) {
    case 8: case 12:
        if (PickNextNodeToFollowPath(paths, car, pilot, in.timeInMs, random)) {
            // 0x434CE5 / 0x434D23: the route has ended.
            pilot.mission = pilot.mission == 8 ? 9 : 13;
            return heading(pilot.destination.x, pilot.destination.y);
        }
        return std::nullopt;
    case 2: case 4: case 43:
        // 0x432B94: after the player (CWorld::FindPlayerCoors).
        if (!m) {
            break;
        }
        if (PickNextNodeToChaseCar(paths, car, pilot, m->playerPosition, m->weatherRegion, bmx, random)) {
            // 0x434DC4 / 0x434D61 / 0x434DB4: RAMPLAYER_CLOSE, BLOCKPLAYER_CLOSE, 44, at the player.
            pilot.mission = pilot.mission == 2 ? 3 : pilot.mission == 4 ? 5 : 44;
            return heading(m->playerPosition.x, m->playerPosition.y);
        }
        return std::nullopt;
    case 15: case 17: case 52: case 54: case 61: case 65: case 66: case 67: case 68: {
        // 0x432BE7: after AutoPilot::targetCar.
        const std::optional<CarMissionTarget> target =
            m && m->target && pilot.targetCar >= 0 ? m->target(pilot.targetCar) : std::nullopt;
        if (!target) {
            break;
        }
        const Vector3 position = target->matrix.position;
        if (PickNextNodeToChaseCar(paths, car, pilot, position, m->weatherRegion, bmx, random)) {
            switch (pilot.mission) {
            case 15: pilot.mission = 16; break;              // 0x434DD4: RAMCAR_CLOSE
            case 17: pilot.mission = 18; break;              // 0x434E30: BLOCKCAR_CLOSE
            case 52: case 54: case 61: return std::nullopt;  // 0x434E63: on along the road
            default: pilot.mission = static_cast<std::uint8_t>(pilot.mission - 36); break; // 0x434E49: 29..32
            }
            return heading(position.x, position.y);
        }
        return std::nullopt;
    }
    default:
        CarAI::PickNextNodeRandomly(paths, car, pilot, in.timeInMs, random);
        return std::nullopt;
    }
    // A chase without its target (the exe reads through a null pointer): picks randomly.
    if (m && m->unportedMission) {
        *m->unportedMission = pilot.mission;
    }
    CarAI::PickNextNodeRandomly(paths, car, pilot, in.timeInMs, random);
    return std::nullopt;
}

void CarAIMission::ClearMissionWithoutTarget(AutoPilot& pilot, const CarAIInputs& in) {
    switch (pilot.mission) {
    case 15: case 16: case 17: case 18: case 19: case 27: case 28: case 29: case 30: case 31: case 32: case 37:
    case 52: case 53: case 54: case 55: case 39:
        break;
    default:
        return;
    }
    const bool present = pilot.targetCar >= 0 && in.mission && in.mission->target &&
                         in.mission->target(pilot.targetCar).has_value();
    if (!present) {
        pilot.mission = pilot.mission == 39 ? 42 : 0;
    }
}

CarAIControls CarAIMission::SteerAICarTowardsPointInEscort(const CarAIState& car, const CarMissionTarget& target,
                                                           float offsetX, float offsetY,
                                                           const WeaveThroughTraffic& weave) {
    CarAIControls out;
    out.handbrake = false;
    // The point in the target's frame, a frame of its speed ahead.
    const Vector3 world = TransformPoint(target.matrix, {offsetX, offsetY, 0.0f});
    const float pointX = target.moveSpeed.x + world.x;
    const float pointY = target.moveSpeed.y + world.y;
    float fx = car.forward.x, fy = car.forward.y;
    const float length = std::sqrt(fy * fy + fx * fx);
    if (length == 0.0f) {
        fx = 1.0f;
    } else {
        const float inverse = 1.0f / length;
        fx = inverse * fx;
        fy = inverse * fy;
    }
    // 0x43378F: steered at 3 m of the target's heading beyond the point.
    const float aimX = target.matrix.forward.x * 3.0f + pointX;
    const float aimY = target.matrix.forward.y * 3.0f + pointY;
    float angle = GetATanOfXY(aimX - car.position.x, aimY - car.position.y);
    const float heading = GetATanOfXY(fx, fy);
    if (weave) {
        angle = weave(angle, heading);
    }
    float steer = angle - heading;
    while (steer < -kPi) {
        steer = steer + kTwoPi;
    }
    while (steer > kPi) {
        steer = steer - kTwoPi;
    }
    const float maxSteer = CarAI::FindMaxSteerAngle(car.moveSpeed);
    if (steer < -maxSteer) {
        steer = -maxSteer;
    }
    if (steer > maxSteer) {
        steer = maxSteer;
    }
    // 0x4338F3: how far ahead of the car the point lies, and how far it is.
    const float dx = pointX - car.position.x, dy = pointY - car.position.y;
    const float ahead = dy * fy + dx * fx;
    const float distance = std::sqrt(dy * dy + dx * dx);
    float wanted;
    if (!(ahead > 0.5f)) {
        if (distance < 15.0f) {
            // 0x433A64: beside or behind the point and close: wait, braking hard well behind it.
            out.steerAngle = 0.0f;
            out.gasPedal = 0.0f;
            out.brakePedal = ahead < -3.0f ? 1.0f : 0.1f;
            return out;
        }
        wanted = 8.0f;
    } else {
        const Vector3& t = target.moveSpeed;
        const float targetSpeed = std::sqrt(t.x * t.x + t.y * t.y + t.z * t.z) * 60.0f;
        if (!(distance < 15.0f)) {
            wanted = 300.0f;
        } else {
            const float excess = ahead - 0.5f - 0.1f;
            const float limited = 4.0f < excess ? 4.0f : excess;
            const float far = distance * 3.5f;
            wanted = !(targetSpeed + limited > far) ? far : limited + targetSpeed;
        }
        const float cap = targetSpeed + 10.0f;
        if (!(wanted < cap)) {
            wanted = cap;
        }
    }
    const Vector3& v = car.moveSpeed;
    const float speed = std::sqrt(v.z * v.z + v.y * v.y + v.x * v.x) * 60.0f;
    const float difference = wanted - speed;
    out.brakePedal = 0.0f;
    if (!(difference > 0.0f)) {
        const float brake = difference * std::bit_cast<float>(0xBD4CCCCDu); // -0.05
        out.gasPedal = 0.0f;
        out.brakePedal = 0.5f < brake ? 0.5f : brake;
    } else if (!(speed < 25.0f)) {
        out.gasPedal = 1.0f;
    } else {
        const float gas = difference * 0.1f;
        out.gasPedal = 1.0f < gas ? 1.0f : gas;
    }
    out.steerAngle = steer;
    return out;
}

CarAIControls CarAIMission::SteerAICarWithPhysicsOnlyMission(const PathFind& paths, const CarAIState& car,
                                                             AutoPilot& pilot, const CarAIInputs& in, CrtRandom& random) {
    CarAIControls out;
    const CarMissionInputs* m = in.mission;
    const auto stop = [&out]() {
        // MISSION_NONE (0x436ABF) and the emergency stops 10 and 11: the wheel straight, no gas,
        // the handbrake and half the brake.
        out.steerAngle = 0.0f;
        out.gasPedal = 0.0f;
        out.handbrake = true;
        out.brakePedal = 0.5f;
        return out;
    };
    const auto heading = [&](float x, float y) {
        return SteerAICarWithPhysicsHeadingForTarget(car, pilot, x, y, m ? m->weave : WeaveThroughTraffic{},
                                                     m ? m->bmxControlPedaling : nullptr);
    };
    switch (pilot.mission) {
    case 0: case 10: case 11:
        return stop();
    case 9: case 13: case 24:
        // GOTOCOORDINATES_STRAIGHTLINE(_ACCURATE), SLOWLY_DRIVE_TOWARDS_PLAYER_1: straight at
        // CAutoPilot::m_vecDestinationCoors.
        return heading(pilot.destination.x, pilot.destination.y);
    case 25:
        if (m) {
            return heading(m->playerPosition.x, m->playerPosition.y);
        }
        break;
    case 2: case 4: case 12: case 15: case 17: case 43: case 52: case 54: case 61: case 65: case 66: case 67: case 68:
        // The rest of the missions that follow the roads (0x436AF7); RAMPLAYER_FARAWAY (2) and
        // BLOCKPLAYER_FARAWAY (4) among them (jump table 0x437BD4).
        return CarAI::SteerAICarWithPhysicsFollowPath(paths, car, pilot, in, random);
    case 3:
        return SteerRamPlayerClose(car, pilot, in);
    case 5:
        // 0x437232: BLOCKPLAYER_CLOSE at the player's coordinates and speed.
        if (m) {
            return SteerAICarWithPhysicsTryingToBlockTarget(car, pilot, m->playerPosition.x, m->playerPosition.y,
                                                            m->playerSpeed.x, m->playerSpeed.y, m->weave);
        }
        break;
    case 6:
        // 0x43731B: BLOCKPLAYER_HANDBRAKESTOP.
        if (m) {
            return SteerAICarWithPhysicsTryingToBlockTargetStop(car, pilot, m->playerPosition.x, m->playerPosition.y,
                                                                m->playerSpeed.x, m->playerSpeed.y, in);
        }
        break;
    case 29: case 30: case 31: case 32: {
        // ESCORT_LEFT / RIGHT / REAR / FRONT (0x437700): beside, behind or ahead of the target by
        // the two bounding boxes and 2 m (sideways) or 7 m (along).
        const std::optional<CarMissionTarget> target =
            m && m->target && pilot.targetCar >= 0 ? m->target(pilot.targetCar) : std::nullopt;
        if (!target) {
            break;
        }
        float x = 0.0f, y = 0.0f;
        if (pilot.mission <= 30) {
            x = target->boxMax.x + car.boxMax.x + 2.0f;
            x = pilot.mission == 29 ? -x : x;
        } else {
            y = target->boxMax.y + car.boxMax.y + 7.0f;
            y = pilot.mission == 31 ? -y : y;
        }
        return SteerAICarTowardsPointInEscort(car, *target, x, y, m->weave);
    }
    case 7: case 27: case 28:
        // WAITFORDELETION and the protection missions write nothing: the zeros
        // SteerAICarWithPhysics starts its controls with.
        return out;
    default:
        break;
    }
    if (m && m->unportedMission) {
        *m->unportedMission = pilot.mission;
    }
    return stop();
}

}
