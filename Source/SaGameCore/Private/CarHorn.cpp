// The horn of AI vehicles, read in the gta_sa.exe 1.0 US disassembly: CAutomobile::PlayCarHorn
// (0x6A3770), PlayHornIfNecessary (0x6A3820), ReduceHornCounter (0x6A29A0) and
// HasCarStoppedBecauseOfLight (0x44D520, which jumps to 0x156E9C0). gta-reversed gives the names;
// it does not reverse the last one.
#include "CarHorn.h"

#include "PathFind.h"

namespace sa {
namespace {

constexpr std::uint8_t kStatusWrecked = 5, kStatusSimple = 2, kStatusPhysics = 3;
constexpr std::uint32_t kHornCounterStart = 45;

// Whether a link of `from` leads to `to` along a navigation link with a traffic light (flags & 3).
bool LinkHasLight(const std::array<PathArea, 64>& areas, PathNodeAddress from, PathNodeAddress to) {
    if (from.area >= 64 || !areas[from.area].loaded) {
        return false;
    }
    const PathArea& area = areas[from.area];
    if (from.node >= area.nodes.size()) {
        return false;
    }
    const PathNode& node = area.nodes[from.node];
    for (unsigned i = 0; i < node.NumLinks(); ++i) {
        const std::size_t index = static_cast<std::size_t>(static_cast<std::int32_t>(node.baseLink) + static_cast<std::int32_t>(i));
        if (index >= area.links.size() || !(area.links[index] == to) || index >= area.navigationLinks.size()) {
            continue;
        }
        const std::uint16_t navi = area.navigationLinks[index];
        const PathArea& naviArea = areas[navi >> 10];
        if (!naviArea.loaded || (navi & 0x3FFu) >= naviArea.navigation.size()) {
            continue;
        }
        if ((naviArea.navigation[navi & 0x3FFu].flags & 3u) != 0) {
            return true;
        }
    }
    return false;
}

}

bool CarHorn::CanUpdateHornCounter(const VehicleHorn& horn, std::uint8_t status) {
    return horn.alarmState == 0 || horn.alarmState == -1 || status == kStatusWrecked;
}

CarHornResult CarHorn::PlayCarHorn(VehicleHorn& horn, std::uint8_t status, bool hasDriver, bool honkAtCar,
                                   const std::function<int()>& rand) {
    // 0x6A3770
    CarHornResult out;
    if (!CanUpdateHornCounter(horn, status) || horn.hornCounter != 0) {
        return out;
    }
    if (horn.carHornTimer > 0) {
        --horn.carHornTimer;
        return out;
    }
    // (rand() & 0x7F) + 150 in a byte: a pause of 150..255 or 0..21 calls.
    horn.carHornTimer = static_cast<std::uint8_t>((rand() & 0x7F) + 0x96);
    const unsigned kind = horn.carHornTimer & 7u;
    if (kind >= 4) {
        out.driverSays = hasDriver; // the driver complains instead
        return out;
    }
    if (kind >= 2) {
        out.driverSays = hasDriver && honkAtCar;
    }
    horn.hornCounter = kHornCounterStart;
    out.hornStarted = true;
    return out;
}

bool CarHorn::HasCarStoppedBecauseOfLight(const std::array<PathArea, 64>& areas, const AutoPilot& pilot,
                                          std::uint8_t status) {
    // 0x156E9C0
    if (status != kStatusSimple && status != kStatusPhysics) {
        return false;
    }
    const auto loaded = [&areas](PathNodeAddress a) { return a.area < 64 && areas[a.area].loaded; };
    if (!loaded(pilot.currentNode) || !loaded(pilot.nextNode)) {
        return false;
    }
    if (LinkHasLight(areas, pilot.currentNode, pilot.nextNode)) {
        return true;
    }
    if (pilot.previousNode.area == 0xFFFF || !loaded(pilot.previousNode)) {
        return false;
    }
    return LinkHasLight(areas, pilot.previousNode, pilot.currentNode);
}

CarHornResult CarHorn::PlayHornIfNecessary(const std::array<PathArea, 64>& areas, VehicleHorn& horn,
                                           const AutoPilot& pilot, std::uint8_t status, bool hasDriver,
                                           const std::function<int()>& rand) {
    // 0x6A3820
    if ((pilot.honkAtCar || pilot.honkAtPed) && !HasCarStoppedBecauseOfLight(areas, pilot, status)) {
        return PlayCarHorn(horn, status, hasDriver, pilot.honkAtCar, rand);
    }
    return {};
}

void CarHorn::ReduceHornCounter(VehicleHorn& horn) {
    // 0x6A29A0
    if (horn.hornCounter > 0) {
        --horn.hornCounter;
    }
}

}
