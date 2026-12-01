// The route part of CCarCtrl's cruising AI, read in the gta_sa.exe 1.0 US disassembly:
// PickNextNodeRandomly (0x42DE80), FindPathDirection (0x422090), IsThisAnAppropriateNode
// (0x42DAB0) and ThisVehicleShouldTryNotToTurn (0x421FE0, the models of its jump table at
// 0x422010). InitSequence (0x421740) follows gta-reversed.
#include "CarAI.h"

#include "CarRails.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace sa {
namespace {

bool Loaded(const PathFind& paths, std::uint16_t area) { return area < 64 && paths.Areas()[area].loaded; }

const PathNode* Node(const PathFind& paths, PathNodeAddress address) {
    return Loaded(paths, address.area) ? paths.GetPathNode(address) : nullptr;
}

PathNodeAddress LinkOf(const PathFind& paths, const PathNode& node, unsigned index) {
    return paths.Areas()[node.address.area].links[static_cast<std::size_t>(node.baseLink) + index];
}

NaviAddress NaviOf(const PathFind& paths, const PathNode& node, unsigned index) {
    const auto& area = paths.Areas()[node.address.area];
    const std::size_t at = static_cast<std::size_t>(node.baseLink) + index;
    return at < area.navigationLinks.size() ? area.navigationLinks[at] : kNoNavi;
}

// The address order the executable compares as one 32-bit value (area in the low word).
bool AddressBelow(PathNodeAddress a, PathNodeAddress b) {
    return a.area != b.area ? a.area < b.area : a.node < b.node;
}

// CCarCtrl::ThisVehicleShouldTryNotToTurn: trucks, buses and coaches go straight on.
bool ShouldTryNotToTurn(std::int32_t model) {
    constexpr std::array<std::int32_t, 9> kModels{403, 406, 431, 437, 443, 455, 514, 515, 524};
    return std::find(kModels.begin(), kModels.end(), model) != kModels.end();
}

// The lanes leaving `from` on a link whose navigation node is `navi`.
bool NoLanesAwayFrom(const PathNavigationNode& navi, PathNodeAddress from) {
    return navi.attachedTo == from ? (navi.lanes & 0x38) == 0 : (navi.lanes & 7) == 0;
}

// CCarCtrl::InitSequence and the order PickNextNodeRandomly walks the links in.
struct Sequence {
    int count{}, offset{};
    bool otherWay{};
    int At(int i) const { return otherWay ? (offset + i) % count : (count - i + offset) % count; }
};

Sequence InitSequence(int count, CrtRandom& random) {
    Sequence s;
    s.count = count;
    s.offset = random.Next() % count;
    s.otherWay = (random.Next() / 4) % 2 != 0;
    return s;
}

}

const PathNavigationNode* CarAI::Navigation(const PathFind& paths, NaviAddress address) {
    if (address == kNoNavi) {
        return nullptr;
    }
    const unsigned area = address >> 10, index = address & 0x3FF;
    if (!Loaded(paths, static_cast<std::uint16_t>(area)) || index >= paths.Areas()[area].navigation.size()) {
        return nullptr;
    }
    return &paths.Areas()[area].navigation[index];
}

NaviAddress CarAI::NaviBetween(const PathFind& paths, PathNodeAddress from, PathNodeAddress to) {
    const PathNode* node = Node(paths, from);
    if (!node) {
        return kNoNavi;
    }
    for (unsigned i = 0; i < node->NumLinks(); ++i) {
        if (LinkOf(paths, *node, i) == to) {
            return NaviOf(paths, *node, i);
        }
    }
    return kNoNavi;
}

Vector3 CarAI::LanePoint(const PathNavigationNode& navi, std::int8_t sign, std::int8_t lane, bool bike) {
    // CCarPathLink::OneWayLaneOffset (0x44DB00) inline.
    const unsigned toward = navi.lanes & 7, away = (navi.lanes >> 3) & 7;
    float laneStart;
    if (toward == 0) {
        laneStart = 0.5f - static_cast<float>(away) * 0.5f;
    } else if (away == 0) {
        laneStart = 0.5f - static_cast<float>(toward) * 0.5f;
    } else {
        laneStart = static_cast<float>(static_cast<std::uint8_t>(navi.width)) * 0.0115741f + 0.5f;
    }
    float offset = (laneStart + static_cast<float>(lane)) * 5.4f;
    if (bike) {
        offset += 1.458f;
    }
    const float dx = static_cast<float>(sign) * (static_cast<float>(navi.direction[0]) * 0.01f);
    const float dy = static_cast<float>(sign) * (static_cast<float>(navi.direction[1]) * 0.01f);
    return {static_cast<float>(navi.position[0]) * 0.125f + offset * dy,
            static_cast<float>(navi.position[1]) * 0.125f - offset * dx, 0.0f};
}

int CarAI::FindPathDirection(const PathFind& paths, PathNodeAddress previous, PathNodeAddress current,
                             PathNodeAddress next, bool& sharp) {
    sharp = false;
    const PathNode* a = Node(paths, previous);
    const PathNode* b = Node(paths, current);
    const PathNode* c = Node(paths, next);
    if (!previous.IsValid() || !current.IsValid() || !next.IsValid() || !a || !b || !c) {
        return 0;
    }
    float inX = b->Position().x - a->Position().x, inY = b->Position().y - a->Position().y;
    const float inLength = std::sqrt(inY * inY + inX * inX);
    if (inLength == 0.0f) {
        return 0;
    }
    float outX = c->Position().x - b->Position().x, outY = c->Position().y - b->Position().y;
    const float outLength = std::sqrt(outY * outY + outX * outX);
    if (outLength == 0.0f) {
        return 0;
    }
    inX *= 1.0f / inLength;
    inY *= 1.0f / inLength;
    outX *= 1.0f / outLength;
    outY *= 1.0f / outLength;
    const float cross = inX * outY - outX * inY;
    const float dot = inY * outY + outX * inX;
    if (dot > 0.4f) {
        return 1;
    }
    if (dot < -0.3f) {
        sharp = true;
    }
    return cross > 0.0f ? 4 : 2;
}

bool CarAI::IsThisAnAppropriateNode(const PathFind& paths, const CarAIState& car, PathNodeAddress previous,
                                    PathNodeAddress current, PathNodeAddress next, bool noLanesThisWay) {
    const PathNode* to = Node(paths, next);
    if (!to || next == previous) {
        return false;
    }
    const PathNode* from = Node(paths, current);
    if (!from) {
        return false;
    }
    // A water link only for the boats; model 539 (vortex) goes both ways.
    if (to->Water() != from->Water() && car.model != 539) {
        return false;
    }
    switch ((to->flags >> 20) & 15) {
    case 1:
    case 2:
        // Road block and parking nodes: their tests (the car's mission, the facing of the
        // node and a clear space) are not ported; a cruising car keeps off them.
        return false;
    case 5:
    case 10:
        if (noLanesThisWay || car.boxMax.z < 2.0f) {
            return false;
        }
        break;
    case 8:
    case 9:
        if (noLanesThisWay || car.boxMax.z > 1.5f || car.boxMax.x > 2.0f || car.boxMax.y > 4.0f) {
            return false;
        }
        break;
    default:
        break;
    }
    // A random car (m_nCreatedBy 1) skips the mission-car test. Into a no-cars-unless-
    // permitted (0x10) or switched off (0x20) node only from one.
    const std::uint8_t toFlags = static_cast<std::uint8_t>(to->flags), fromFlags = static_cast<std::uint8_t>(from->flags);
    if ((toFlags & 0x10) && !(fromFlags & 0x10)) {
        return false;
    }
    if ((toFlags & 0x20) && !(fromFlags & 0x20)) {
        return false;
    }
    return !noLanesThisWay;
}

void CarAI::PickNextNodeRandomly(const PathFind& paths, const CarAIState& car, AutoPilot& pilot,
                                 std::uint32_t timeInMs, CrtRandom& random) {
    if (car.randomSeed) {
        random.Seed(car.randomSeed);
    }
    const PathNodeAddress oldCurrent = pilot.currentNode, oldNext = pilot.nextNode;
    const PathNode* reached = Node(paths, oldNext);
    const PathNavigationNode* onLink = Navigation(paths, pilot.nextNavi);
    if (!Node(paths, oldCurrent) || !reached || !onLink) {
        return;
    }
    const int links = static_cast<int>(reached->NumLinks());
    // The link being driven: its lanes into the node reached and whether it is one way.
    int lanesInto;
    bool oneWay;
    if (onLink->attachedTo == oldNext) {
        lanesInto = onLink->lanes & 7;
        oneWay = (onLink->lanes & 0x38) == 0;
    } else {
        lanesInto = (onLink->lanes >> 3) & 7;
        oneWay = (onLink->lanes & 7) == 0;
    }
    // The turns this lane may take: left from the leftmost, right from the rightmost,
    // straight on from the middle lanes or on roads of fewer than three lanes.
    unsigned allowed = 0;
    if (pilot.nextLane == 0) {
        allowed = 4;
    }
    if (pilot.nextLane == lanesInto - 1) {
        allowed |= 2;
    }
    if (lanesInto < 3 || allowed == 0) {
        allowed |= 1;
    }
    pilot.previousNode = oldCurrent;
    pilot.currentNode = oldNext;
    if (ShouldTryNotToTurn(car.model)) {
        allowed = 1;
    }
    NaviAddress chosenNavi = kNoNavi;
    bool chosen = false;
    if (links > 0) {
        const Sequence order = InitSequence(links, random);
        for (int i = 0; i < links && !chosen; ++i) {
            const unsigned index = static_cast<unsigned>(order.At(i));
            const PathNodeAddress link = LinkOf(paths, *reached, index);
            pilot.nextNode = link;
            if (!Loaded(paths, link.area)) {
                continue;
            }
            bool sharp = false;
            const int direction = FindPathDirection(paths, oldCurrent, pilot.currentNode, link, sharp);
            const NaviAddress navi = NaviOf(paths, *reached, index);
            const PathNavigationNode* naviNode = Navigation(paths, navi);
            if (!naviNode || (pilot.onRails && sharp)) {
                continue;
            }
            const bool noLanesThisWay = NoLanesAwayFrom(*naviNode, oldNext);
            const bool noLanesBack = naviNode->attachedTo == oldNext ? (naviNode->lanes & 7) == 0
                                                                     : (naviNode->lanes & 0x38) == 0;
            if (IsThisAnAppropriateNode(paths, car, oldCurrent, pilot.currentNode, link, noLanesThisWay) &&
                (static_cast<unsigned>(direction) & allowed) != 0 && (!oneWay || !noLanesBack)) {
                chosenNavi = navi;
                chosen = true;
            }
        }
        // Any link onward with lanes this way, kept off switched-off roads unless already on one.
        for (int i = 0; i < links && !chosen; ++i) {
            const unsigned index = static_cast<unsigned>(order.At(i));
            const PathNodeAddress link = LinkOf(paths, *reached, index);
            pilot.nextNode = link;
            const PathNavigationNode* naviNode = Loaded(paths, link.area) ? Navigation(paths, NaviOf(paths, *reached, index)) : nullptr;
            if (!naviNode || link == oldCurrent || NoLanesAwayFrom(*naviNode, oldNext)) {
                continue;
            }
            const PathNode* linked = Node(paths, link);
            const PathNode* behind = Node(paths, oldCurrent);
            if (!(linked->flags & 0x20) || (behind && (behind->flags & 0x20))) {
                chosenNavi = NaviOf(paths, *reached, index);
                chosen = true;
            }
        }
        for (int i = 0; i < links && !chosen; ++i) {
            const unsigned index = static_cast<unsigned>(order.At(i));
            const PathNodeAddress link = LinkOf(paths, *reached, index);
            pilot.nextNode = link;
            const PathNavigationNode* naviNode = Loaded(paths, link.area) ? Navigation(paths, NaviOf(paths, *reached, index)) : nullptr;
            if (naviNode && link != oldCurrent && !NoLanesAwayFrom(*naviNode, oldNext)) {
                chosenNavi = NaviOf(paths, *reached, index);
                chosen = true;
            }
        }
    }
    if (!chosen) {
        // Nowhere else to go: back the way it came.
        pilot.nextNode = oldCurrent;
        chosenNavi = pilot.nextNavi;
    }
    // 0x42E468: a car on rails that has to go back the way it came does so under real physics.
    if (pilot.nextNode == oldCurrent && pilot.onRails) {
        SwitchVehicleToRealPhysics(pilot, timeInMs);
    }
    // The node types of the node ahead and the node reached: waits and the missions the
    // ported cruising does not drive (types 1 and 2 stop the car).
    if (const PathNode* ahead = Node(paths, pilot.nextNode)) {
        switch ((ahead->flags >> 20) & 15) {
        case 1:
            pilot.tempAction = 0;
            pilot.timeToStartMission = timeInMs + 2000;
            pilot.timeSwitchedToRealPhysics = timeInMs;
            pilot.mission = 0x2E;
            pilot.drivingStyle = DrivingStyle::StopForCars;
            pilot.onRails = false;  // 0x42E570: STATUS_PHYSICS
            break;
        case 2:
            pilot.tempAction = 0;
            pilot.timeToStartMission = timeInMs + 2000;
            pilot.timeSwitchedToRealPhysics = timeInMs;
            pilot.mission = 0x2D;
            pilot.drivingStyle = DrivingStyle::StopForCars;
            pilot.onRails = false;
            break;
        case 10:
            pilot.tempAction = 1;
            pilot.tempActionTime = timeInMs + 10000;
            if (pilot.onRails) {
                CarRails::ModifySpeed(paths, pilot, 0.0f, timeInMs);
            }
            break;
        default:
            break;
        }
    }
    if (((reached->flags >> 20) & 15) == 9) {
        pilot.tempAction = 1;
        pilot.tempActionTime = timeInMs + 4500;
        if (pilot.onRails) {
            CarRails::ModifySpeed(paths, pilot, 0.0f, timeInMs);
        }
    }
    // 0x42E60C: the next curve starts when this one ends.
    pilot.timeEnteredCurve += pilot.timeToSpendOnCurve;
    pilot.previousNavi = pilot.currentNavi;
    pilot.currentNavi = pilot.nextNavi;
    pilot.previousDirection = pilot.currentDirection;
    pilot.currentDirection = pilot.nextDirection;
    pilot.currentLane = pilot.nextLane;
    pilot.nextNavi = chosenNavi;
    int lanes = 1;
    const PathNavigationNode* nextLink = Navigation(paths, chosenNavi);
    if (AddressBelow(oldNext, pilot.nextNode)) {
        pilot.nextDirection = -1;
        if (nextLink) {
            lanes = (nextLink->lanes >> 3) & 7;
        }
    } else {
        pilot.nextDirection = 1;
        if (nextLink) {
            lanes = nextLink->lanes & 7;
        }
    }
    // On links longer than 16 m a car changes lane now and then.
    const PathNode* a = Node(paths, pilot.currentNode);
    const PathNode* b = Node(paths, pilot.nextNode);
    if (a && b) {
        const float dx = b->Position().x - a->Position().x, dy = b->Position().y - a->Position().y;
        if (dx * dx + dy * dy > 256.0f && --pilot.laneChangeCounter == 0) {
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
    } else if (pilot.stayInSlowLane) {
        pilot.nextLane = static_cast<std::int8_t>(lanes - 1 < 0 ? 0 : lanes - 1);
    }
    // 0x42EC4A: a car on rails gets the time of its new curve, at least 10 ms.
    if (pilot.onRails && CarAI::Navigation(paths, pilot.currentNavi) && CarAI::Navigation(paths, pilot.nextNavi)) {
        const std::int32_t time = CarRails::CurveTime(paths, pilot);
        pilot.timeToSpendOnCurve = static_cast<std::uint32_t>(time > 10 ? time : 10);
    }
}

}
