// How a script's mission car joins the road system and changes mission on the way, read in the
// gta_sa.exe 1.0 US disassembly (x87 at 24-bit precision): CPathFind::FindNodeClosestToCoorsFavourDirection
// (0x44FCE0) and RemoveBadStartNode (0x44E4F0), CCarCtrl::FindLinksToGoWithTheseNodes (0x42B470),
// JoinCarWithRoadSystem (0x42F5A0) and JoinCarWithRoadSystemGotoCoors (0x42F870, whose body runs
// through the protection stub and was read from its trace, tools/exe_trace_car_call.py), CCarAI's
// GetCarToGoToCoors family (0x41CE30, 0x41D0E0, 0x41CFB0) and the mission changes of
// CCarAI::UpdateCarAI (0x41DA30).
#include "CarAIMission.h"

#include "Weather.h"

#include <algorithm>
#include <cmath>

namespace sa {
namespace {

bool AreaLoaded(const PathFind& paths, std::uint16_t area) { return area < 64 && paths.Areas()[area].loaded; }

const PathNode* LoadedNode(const PathFind& paths, PathNodeAddress address) {
    return address.IsValid() && AreaLoaded(paths, address.area) ? paths.GetPathNode(address) : nullptr;
}

// The address order the exe compares as one 32-bit value (area in the low word).
bool AddressBelow(PathNodeAddress a, PathNodeAddress b) {
    return a.area != b.area ? a.area < b.area : a.node < b.node;
}

PathNodeAddress LinkAt(const PathFind& paths, const PathNode& node, unsigned index) {
    return paths.Areas()[node.address.area].links[static_cast<std::size_t>(node.baseLink) + index];
}

NaviAddress NaviAt(const PathFind& paths, const PathNode& node, unsigned index) {
    const auto& area = paths.Areas()[node.address.area];
    const std::size_t at = static_cast<std::size_t>(node.baseLink) + index;
    return at < area.navigationLinks.size() ? area.navigationLinks[at] : kNoNavi;
}

float PlaneDistance(const Vector3& a, const Vector3& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y));
}

// The common part of the GetCarToGoToCoors family (0x41CF19): the style, no temporary action, the
// cruise speed 20 when asked and the mission time now (the host keeps the car STATUS_PHYSICS).
void SetUpGoTo(AutoPilot& pilot, DrivingStyle style, bool setCruiseSpeed, std::uint32_t timeInMs) {
    pilot.drivingStyle = style;
    pilot.tempAction = 0;
    if (setCruiseSpeed) {
        pilot.cruiseSpeed = 20;
    }
    pilot.timeToStartMission = timeInMs;
}

// Both distances of the point from the destination within `limit` (fabs, <=).
bool NearDestination(const AutoPilot& pilot, const Vector3& point, float limit) {
    return std::fabs(point.x - pilot.destination.x) <= limit && std::fabs(point.y - pilot.destination.y) <= limit;
}

}

PathNodeAddress CarAIMission::FindNodeClosestToCoorsFavourDirection(const PathFind& paths, const Vector3& point,
                                                                    PathType type, float directionX,
                                                                    float directionY) {
    float dirX = directionX, dirY = directionY;
    const float length = std::sqrt(dirY * dirY + dirX * dirX);
    if (length == 0.0f) {
        dirX = 1.0f;
    } else {
        const float inverse = 1.0f / length;
        dirY = inverse * dirY;
        dirX = inverse * dirX;
    }
    PathNodeAddress best;
    float bestScore = 10000.0f;
    for (std::uint16_t areaIndex = 0; areaIndex < 64; ++areaIndex) {
        const PathArea& area = paths.Areas()[areaIndex];
        if (!area.loaded) {
            continue;
        }
        const std::size_t begin = type == PathType::Vehicle ? 0 : area.vehicleNodes;
        const std::size_t end = type == PathType::Vehicle ? area.vehicleNodes : area.nodes.size();
        for (std::size_t i = begin; i < end && i < area.nodes.size(); ++i) {
            const PathNode& node = area.nodes[i];
            const float nx = static_cast<float>(node.position[0]) * 0.125f;
            const float ny = static_cast<float>(node.position[1]) * 0.125f;
            const float nz = static_cast<float>(node.position[2]) * 0.125f;
            float score = std::fabs(nx - point.x) + std::fabs(ny - point.y) + std::fabs(nz - point.z) * 3.0f;
            if (!(score < bestScore)) {
                continue;
            }
            const float dx = nx - point.x;
            float dy = ny - point.y;
            float ux;
            const float distance = std::sqrt(dx * dx + dy * dy);
            if (distance == 0.0f) {
                ux = 1.0f;
            } else {
                const float inverse = 1.0f / distance;
                dy = inverse * dy;
                ux = inverse * dx;
            }
            score = score - ((dy * dirY + ux * dirX) - 1.0f) * 20.0f;
            if (score < bestScore) {
                best = {areaIndex, static_cast<std::uint16_t>(i)};
                bestScore = score;
            }
        }
    }
    return best;
}

void CarAIMission::RemoveBadStartNode(const PathFind& paths, const Vector3& point, AutoPilot& pilot) {
    if (static_cast<std::int16_t>(pilot.pathFindNodesCount) < 2) {
        return;
    }
    const PathNode* first = LoadedNode(paths, pilot.pathFindNodes[0]);
    const PathNode* second = LoadedNode(paths, pilot.pathFindNodes[1]);
    if (!first || !second) {
        return;
    }
    const Vector3 a = first->Position(), b = second->Position();
    // 0x44E58E: the point lies between the two nodes when they are on opposite sides of it.
    const float along = (a.y - point.y) * (b.y - point.y) + (b.x - point.x) * (a.x - point.x);
    if (along < 0.0f) {
        RemoveOnePathNode(pilot);
    }
}

void CarAIMission::FindLinksToGoWithTheseNodes(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                               CrtRandom& random) {
    if (car.randomSeed) {
        random.Seed(car.randomSeed);
    }
    const PathNode* current = LoadedNode(paths, pilot.currentNode);
    if (!current) {
        return;
    }
    // The link to the next node (the exe looks at no more than 12).
    unsigned toNext = 0;
    while (toNext < 12 && toNext < current->NumLinks() && LinkAt(paths, *current, toNext) != pilot.nextNode) {
        ++toNext;
    }
    pilot.nextNavi = NaviAt(paths, *current, toNext);
    pilot.nextDirection = AddressBelow(pilot.currentNode, pilot.nextNode) ? -1 : 1;
    const unsigned links = current->NumLinks();
    int chosen = 0;
    if (links != 1) {
        // 0x42B4FF: the current link is the other link of the node nearest the car.
        int best = -1;
        float nearest = 999999.9f;
        for (unsigned i = 0; i < links; ++i) {
            const PathNodeAddress other = LinkAt(paths, *current, i);
            const PathNode* node = other == pilot.nextNode ? nullptr : LoadedNode(paths, other);
            if (!node) {
                continue;
            }
            const float distance = DistToLine(current->Position(), node->Position(), car.position);
            if (distance < nearest) {
                nearest = distance;
                best = static_cast<int>(i);
            }
        }
        chosen = best < 0 ? 0 : best;
    }
    pilot.currentNavi = NaviAt(paths, *current, static_cast<unsigned>(chosen));
    pilot.currentDirection = AddressBelow(LinkAt(paths, *current, static_cast<unsigned>(chosen)), pilot.currentNode) ? -1 : 1;
}

void CarAIMission::JoinCarWithRoadSystem(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                         CrtRandom& random) {
    // Only the area words of the nodes are cleared (16-bit stores).
    pilot.previousNode.area = 0xFFFF;
    pilot.currentNode.area = 0xFFFF;
    pilot.nextNode.area = 0xFFFF;
    pilot.currentNavi = kNoNavi;
    pilot.previousNavi = kNoNavi;
    pilot.nextNavi = kNoNavi;
    pilot.pathFindNodesCount = 0;
    const PathNodeAddress closest =
        FindNodeClosestToCoorsFavourDirection(paths, car.position, PathType::Vehicle, car.forward.x, car.forward.y);
    const PathNode* node = closest.area != 0xFFFF ? LoadedNode(paths, closest) : nullptr;
    if (!node) {
        return;
    }
    PathNodeAddress other{0xFFFF, 0};
    float nearest = 999999.9f;
    const float nx = static_cast<float>(node->position[0]) * 0.125f;
    const float ny = static_cast<float>(node->position[1]) * 0.125f;
    for (unsigned i = 0; i < node->NumLinks(); ++i) {
        const PathNodeAddress link = LinkAt(paths, *node, i);
        const PathNode* linked = LoadedNode(paths, link);
        if (!linked) {
            continue;
        }
        const float dx = static_cast<float>(linked->position[0]) * 0.125f - nx;
        const float dy = static_cast<float>(linked->position[1]) * 0.125f - ny;
        const float distance = std::sqrt(dy * dy + dx * dx);
        if (distance < nearest) {
            nearest = distance;
            other = link;
        }
    }
    if (other.area == 0xFFFF) {
        return;
    }
    float fx = car.forward.x;
    const float fy = car.forward.y;
    if (fx == 0.0f && fy == 0.0f) {
        fx = 1.0f;
    }
    const PathNode* linked = paths.GetPathNode(other);
    const float along = (ny - static_cast<float>(linked->position[1]) * 0.125f) * fy +
                        (nx - static_cast<float>(linked->position[0]) * 0.125f) * fx;
    if (along >= 0.0f) {
        pilot.currentNode = other;
        pilot.nextNode = closest;
    } else {
        pilot.currentNode = closest;
        pilot.nextNode = other;
    }
    pilot.previousNode.area = 0xFFFF;
    FindLinksToGoWithTheseNodes(paths, car, pilot, random);
    pilot.currentLane = 0;
    pilot.nextLane = 0;
}

bool CarAIMission::JoinCarWithRoadSystemGotoCoors(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                                  const Vector3& point, bool waterPath, CrtRandom& random) {
    pilot.destination = point;
    PathSearchInputs search;
    search.type = PathType::Vehicle;
    search.origin = car.position;
    search.originHint = {0xFFFF, 0}; // the empty CNodeAddress at 0x8A5F44: the node nearest the car
    search.target = point;
    search.maxNodes = 8;
    search.sameLaneOnly = pilot.cantGoAgainstTraffic;
    search.forbidden = {0xFFFF, 0};
    search.allowWaterTransitions = car.model == 539; // the Vortex
    search.forBoats = waterPath;
    const PathSearchResult route = paths.DoPathSearch(search);
    const std::size_t count = std::min<std::size_t>(route.nodes.size(), pilot.pathFindNodes.size());
    for (std::size_t i = 0; i < count; ++i) {
        pilot.pathFindNodes[i] = route.nodes[i];
    }
    pilot.pathFindNodesCount = static_cast<std::uint16_t>(count);
    RemoveBadStartNode(paths, car.position, pilot);
    if (static_cast<std::int16_t>(pilot.pathFindNodesCount) < 2) {
        // 0x156A5E8: too short a route: on the nearest road, heading straight for the point.
        JoinCarWithRoadSystem(paths, car, pilot, random);
        pilot.pathFindNodesCount = 0;
        return true;
    }
    pilot.currentNode = pilot.pathFindNodes[0];
    pilot.previousNode.area = 0xFFFF;
    RemoveOnePathNode(pilot);
    pilot.nextNode = pilot.pathFindNodes[0];
    RemoveOnePathNode(pilot);
    FindLinksToGoWithTheseNodes(paths, car, pilot, random);
    pilot.currentLane = 0;
    pilot.nextLane = 0;
    return false;
}

float CarAIMission::GetCarToGoToCoors(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                      const Vector3& point, DrivingStyle style, bool setCruiseSpeed,
                                      std::uint32_t timeInMs, CrtRandom& random) {
    switch (pilot.mission) {
    case 45: case 46: case 49: case 50:
        break; // parking: left as it is
    default:
        if ((pilot.mission == 8 || pilot.mission == 9) && NearDestination(pilot, point, 5.0f)) {
            break;
        }
        SetUpGoTo(pilot, style, setCruiseSpeed, timeInMs);
        pilot.mission = JoinCarWithRoadSystemGotoCoors(paths, car, pilot, point, false, random) ? 9 : 8;
        break;
    }
    return PlaneDistance(car.position, point);
}

float CarAIMission::GetCarToGoToCoorsAccurate(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                              const Vector3& point, DrivingStyle style, bool setCruiseSpeed,
                                              std::uint32_t timeInMs, CrtRandom& random) {
    if (pilot.mission == 12 || pilot.mission == 13) {
        if (!NearDestination(pilot, point, 2.0f)) {
            pilot.destination = point;
        }
    } else {
        SetUpGoTo(pilot, style, setCruiseSpeed, timeInMs);
        pilot.mission = JoinCarWithRoadSystemGotoCoors(paths, car, pilot, point, false, random) ? 13 : 12;
    }
    return PlaneDistance(car.position, point);
}

float CarAIMission::GetCarToGoToCoorsStraightLine(const CarAIState& car, AutoPilot& pilot, const Vector3& point,
                                                  DrivingStyle style, bool setCruiseSpeed, std::uint32_t timeInMs) {
    if (pilot.mission == 9) {
        if (!NearDestination(pilot, point, 2.0f)) {
            pilot.destination = point;
        }
    } else {
        SetUpGoTo(pilot, style, setCruiseSpeed, timeInMs);
        pilot.destination = point;
        pilot.mission = 9;
    }
    return PlaneDistance(car.position, point);
}

void CarAIMission::UpdateCarAIMission(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                      const CarAIInputs& in, std::uint8_t status, CrtRandom& random) {
    if (status == 4 || status == 5) {
        // 0x41FA82: abandoned or wrecked.
        pilot.cruiseSpeed = 0;
        pilot.mission = 0;
        return;
    }
    if (status != 2 && status != 3 && status != 12) {
        return;
    }
    const float straight = static_cast<float>(pilot.straightLineDistance);
    const auto destinationDistance = [&] {
        const float dx = pilot.destination.x - car.position.x, dy = pilot.destination.y - car.position.y;
        return std::sqrt(dx * dx + dy * dy);
    };
    const auto rejoin = [&](std::uint8_t road) {
        if (straight + 5.0f < destinationDistance() && (in.frameCounter & 7) == 0) {
            pilot.tempAction = 0;
            pilot.mission = JoinCarWithRoadSystemGotoCoors(paths, car, pilot, pilot.destination, false, random)
                                ? static_cast<std::uint8_t>(road + 1)
                                : road;
        }
    };
    const Vector3 player = in.mission ? in.mission->playerPosition : Vector3{};
    const auto playerDistance = [&] {
        const float dx = player.x - car.position.x, dy = player.y - car.position.y;
        return std::sqrt(dx * dx + dy * dy);
    };
    switch (pilot.mission) {
    case 8:
        if (destinationDistance() < straight) {
            pilot.mission = 9;
        }
        break;
    case 9:
        if (destinationDistance() < 3.0f) {
            pilot.tempAction = 0;
            pilot.mission = 0;
        } else {
            rejoin(8);
        }
        break;
    case 12:
        if (destinationDistance() < straight) {
            pilot.mission = 13;
        }
        break;
    case 13:
        if (destinationDistance() < 1.0f) {
            // CCarAI::BackToCruisingIfNoWantedLevel for a parking car (bParking) is not ported.
            pilot.mission = 0;
            pilot.tempAction = 0;
        } else {
            rejoin(12);
        }
        break;
    case 29: case 30: case 31: case 32:
        // 0x41F2E4: far from the player the escort follows the roads (FindSwitchDistanceFar:
        // 50 m for the police, straightLineDistance + 5 m otherwise).
        if (pilot.straightLineDistance < 240) {
            const float far = in.mission && in.mission->lawEnforcer ? 50.0f : straight + 5.0f;
            if (far < playerDistance() &&
                !JoinCarWithRoadSystemGotoCoors(paths, car, pilot, player, false, random)) {
                pilot.mission = static_cast<std::uint8_t>(pilot.mission + 36);
            }
        }
        break;
    case 65: case 66: case 67: case 68:
        if (playerDistance() < straight) {
            pilot.mission = static_cast<std::uint8_t>(pilot.mission - 36);
        }
        break;
    default:
        break;
    }
}

}
