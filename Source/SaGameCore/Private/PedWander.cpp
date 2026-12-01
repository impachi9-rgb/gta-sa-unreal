// CPathFind::FindNextNodeWandering (0x451B70) from the gta_sa.exe 1.0 US disassembly;
// TakeWidthIntoAccountForWandering, CTrafficLights::LightForPeds and CTaskComplexWander's
// UpdateDir / UpdatePathNodes / CreateNextSubTask follow gta-reversed.
#include "PedWander.h"

#include <algorithm>
#include <cmath>

namespace sa {
namespace {

bool Loaded(const PathFind& paths, PathNodeAddress address) {
    return address.IsValid() && address.area < 64 && paths.Areas()[address.area].loaded;
}

// CTaskSimpleScratchHead: its clip (XPRESSscratch) is not played for the wanderers; they stand
// for 2 s, as the reaction wander's stand-in does (PedReactionTasks.cpp).
constexpr std::uint32_t kScratchHeadMs = 2000;

}

void FindNextNodeWandering(const PathFind& paths, PathType type, const Vector3& position, PathNodeAddress& origin,
                           PathNodeAddress& target, std::uint8_t direction, std::uint8_t& outDirection) {
    const PathNodeAddress cameFrom = origin;
    PathNodeAddress node;
    if (origin.area != 0xFFFF) {
        if (!Loaded(paths, origin)) {
            target = {};
            outDirection = 0;
            return;
        }
        // The ped is still at its node: within max(the node's width, 7 m) of it.
        const PathNode& at = *paths.GetPathNode(origin);
        const Vector3 p = at.Position();
        const float dx = position.x - p.x, dy = position.y - p.y, dz = position.z - p.z;
        const float reach = std::max(static_cast<float>(at.width) * 0.125f, 7.0f);
        if (std::sqrt(dz * dz + dy * dy + dx * dx) <= reach) {
            node = origin;
        }
    }
    if (!node.IsValid()) {
        PathClosestOptions options;
        options.type = type;
        options.maxDistance = 999999.875f;
        options.avoidSwitchedOff = false;
        node = paths.FindNodeClosestToCoors(position, options);
    }
    target = {};
    if (!Loaded(paths, node)) {
        outDirection = 0;
        target = node;
        return;
    }
    const PathNode& from = *paths.GetPathNode(node);
    const float angle = static_cast<float>(direction) * 0.785398f;
    const float sine = std::sin(angle), cosine = std::cos(angle);
    float best = -999999.0f;
    for (unsigned i = 0; i < from.NumLinks(); ++i) {
        const PathNodeAddress link = paths.Areas()[node.area].links[static_cast<std::size_t>(from.baseLink) + i];
        if (!Loaded(paths, link)) {
            continue;
        }
        const PathNode& to = *paths.GetPathNode(link);
        if (!(from.flags & 0x20) && (to.flags & 0x20)) {
            continue;
        }
        if (!(from.flags & 0x400) && (to.flags & 0x400)) {
            continue;
        }
        float dx = to.Position().x - from.Position().x, dy = to.Position().y - from.Position().y;
        const float inverse = 1.0f / std::sqrt(dy * dy + dx * dx);
        dx *= inverse;
        dy *= inverse;
        const float score = dy * cosine + dx * sine;
        if (score < best) {
            continue;
        }
        best = score;
        target = link;
        // The eighth of the link: 0 north, then clockwise.
        if (!(dx < 0.0f)) {
            if (std::abs(dy) * 2.0f < dx) outDirection = 2;
            else if (dx * 2.0f < dy) outDirection = 0;
            else if (dx * -2.0f > dy) outDirection = 4;
            else outDirection = dy > 0.0f ? 1 : 3;
        } else {
            if (std::abs(dy) * 2.0f < -dx) outDirection = 6;
            else if (dx * -2.0f < dy) outDirection = 0;
            else if (dx * 2.0f > dy) outDirection = 4;
            else outDirection = dy > 0.0f ? 7 : 5;
        }
    }
    origin = node;
    if (!target.IsValid()) {
        outDirection = 0;
        target = node;
    }
    // Straight back to where the ped came from: the first loaded link of that node instead.
    if (target == cameFrom && Loaded(paths, cameFrom)) {
        const PathNode& back = *paths.GetPathNode(cameFrom);
        for (unsigned i = 0; i < back.NumLinks(); ++i) {
            const PathNodeAddress link = paths.Areas()[cameFrom.area].links[static_cast<std::size_t>(back.baseLink) + i];
            if (Loaded(paths, link)) {
                target = link;
                break;
            }
        }
    }
}

Vector3 TakeWidthIntoAccountForWandering(const PathFind& paths, PathNodeAddress node, std::uint16_t seed) {
    if (!Loaded(paths, node)) {
        return {};
    }
    const PathNode& at = *paths.GetPathNode(node);
    const auto s = static_cast<std::int16_t>(seed);
    const float x = static_cast<float>(at.width * ((s % 16) - 7)) * 0.00775f;
    const float y = static_cast<float>(at.width * (((s / 16) % 16) - 7)) * 0.00775f;
    const Vector3 p = at.Position();
    return {p.x + x, p.y + y, p.z};
}

unsigned LightForPeds(std::uint32_t timeInMs) {
    const std::uint32_t masked = (timeInMs / 2) & 16383;
    // 0x49D416: CMP 0x3C18 (15384); gta-reversed's 16383 - 1000 is one less.
    return masked < 12000 ? 2 : masked < 15384 ? 0 : 1;
}

void PedWander::UpdateDir(const PathFind& paths, const Vector3& position, std::uint32_t frameCounter) {
    std::uint8_t newDirection = direction;
    if (Loaded(paths, nextNode) && paths.GetPathNode(nextNode)->NumLinks() >= 3 && frameCounter != lastUpdateDirFrame &&
        wanderSensibly) {
        lastUpdateDirFrame = frameCounter;
        const unsigned remainder = (3 * frameCounter + randomSeed) % 100;
        if (remainder > 90) {
            newDirection = static_cast<std::uint8_t>((direction + 6) % 8);
        } else if (remainder > 80) {
            newDirection = static_cast<std::uint8_t>((direction + 10) % 8);
        }
    }
    if (newDirection == direction) {
        return;
    }
    // A trial UpdatePathNodes on copies: the new direction is kept when the link it finds
    // turns by at most three eighths.
    PathNodeAddress origin = nextNode, trial;
    std::uint8_t found = direction;
    FindNextNodeWandering(paths, PathType::Pedestrian, position, origin, trial, newDirection, found);
    std::uint8_t high = found <= direction ? direction : found;
    std::uint8_t low = direction;
    if (high == low) {
        low = found;
    }
    if ((high - low + 8) % 8 <= 3) {
        direction = newDirection;
    }
}

// 0x66F4C0.
bool ScanForBlockedNode(const Vector3& point, const WanderBlocker* entity) {
    if (entity == nullptr) {
        return false;
    }
    const float r = entity->boundRadius + 1.0f;
    const float dx = point.x - entity->position.x, dy = point.y - entity->position.y;
    return dy * dy + dx * dx < r * r;
}

// 0x671EF0.
bool PedWander::ScanForBlockedNode(const PathFind& paths, const Vector3& position, PathNodeAddress node,
                                   const WanderBlocker* closestPed, const WanderBlocker* closestVehicle) const {
    Vector3 point = TakeWidthIntoAccountForWandering(paths, node, randomSeed);
    point.z += 1.0f;
    const float dx = point.x - position.x, dy = point.y - position.y;
    if (3.0f * 3.0f < dx * dx + dy * dy) {
        return false;
    }
    return sa::ScanForBlockedNode(point, closestPed) || sa::ScanForBlockedNode(point, closestVehicle);
}

// 0x674560: only m_NextNode's area is tested for -1; the nodes after the blocked one are worked out
// on copies (UpdatePathNodes through the vtable, 0x6745D6), the wander's own stay as they were.
bool PedWander::ScanForBlockedNodes(const PathFind& paths, const Vector3& position, const WanderBlocker* closestPed,
                                    const WanderBlocker* closestVehicle) {
    if (!hasTarget || scratchingHead || goToAborted || nextNode.area == 0xFFFF || !Loaded(paths, nextNode) ||
        !ScanForBlockedNode(paths, position, nextNode, closestPed, closestVehicle)) {
        return false;
    }
    goToAborted = true;
    PathNodeAddress origin = nextNode, after{};
    std::uint8_t outDirection = direction;
    FindNextNodeWandering(paths, PathType::Pedestrian, position, origin, after, direction, outDirection);
    // CNodeAddress::operator== (0x420920) against m_LastNode.
    if ((Loaded(paths, after) && ScanForBlockedNode(paths, position, after, closestPed, closestVehicle)) ||
        after == lastNode) {
        allNodesBlocked = true;
    }
    return true;
}

bool PedWander::Step(const PathFind& paths, const Vector3& position, std::uint32_t frameCounter,
                     std::uint32_t timeInMs, float radius) {
    if (timeInMs < waitUntil) {
        return false;
    }
    const auto updatePathNodes = [&]() {
        lastNode = nextNode;
        nextNode = {};
        FindNextNodeWandering(paths, PathType::Pedestrian, position, lastNode, nextNode, direction, direction);
    };
    if (scratchingHead) {
        // CreateNextSubTask after TASK_SIMPLE_SCRATCH_HEAD (0x6741BB): the next direction.
        scratchingHead = false;
        ++direction;
        updatePathNodes();
        if (!nextNode.IsValid() || !lastNode.IsValid() || nextNode == lastNode) {
            scratchingHead = true;
            waitUntil = timeInMs + kScratchHeadMs;
            return false;
        }
    } else if (!hasTarget) {
        // CreateFirstSubTask.
        UpdateDir(paths, position, frameCounter);
        updatePathNodes();
    } else {
        const float dx = target.x - position.x, dy = target.y - position.y;
        if (!goToAborted && dx * dx + dy * dy > radius * radius) {
            return true;
        }
        goToAborted = false;
        if (allNodesBlocked) {
            // CreateNextSubTask after TASK_SIMPLE_GO_TO_POINT with m_bAllNodesBlocked (0x674140).
            allNodesBlocked = false;
            scratchingHead = true;
            waitUntil = timeInMs + kScratchHeadMs;
            return false;
        }
        // CreateNextSubTask after TASK_SIMPLE_GO_TO_POINT.
        UpdateDir(paths, position, frameCounter);
        updatePathNodes();
        if (nextNode == lastNode) {
            // Stand still 0.5 s, the road-cross look and a scratch of the head before going
            // back; the animations are not played, the ped waits 2.5 s.
            waitUntil = timeInMs + 2500;
        } else if (!Loaded(paths, nextNode) || !Loaded(paths, lastNode)) {
            waitUntil = timeInMs + 2000;
            hasTarget = false;
            return false;
        } else if (wanderSensibly && paths.TestForPedTrafficLight(lastNode, nextNode) && LightForPeds(timeInMs) != 0) {
            // CTaskComplexObserveTrafficLightsAndAchieveHeading: waits for the green man.
            const std::uint32_t masked = (timeInMs / 2) & 16383;
            waitUntil = timeInMs + (masked < 12000 ? (12000 - masked) * 2 : (16384 - masked + 12000) * 2);
        }
    }
    if (!Loaded(paths, nextNode)) {
        hasTarget = false;
        return false;
    }
    target = TakeWidthIntoAccountForWandering(paths, nextNode, randomSeed);
    target.z += 1.0f;
    hasTarget = true;
    return timeInMs >= waitUntil;
}

}
