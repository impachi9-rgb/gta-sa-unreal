#include <limits>
#include "CarCtrl.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

// Expectations from CCarCtrl::GenerateCarCreationCoors2 (0x424210), the head of
// GenerateOneRandomCar (0x430050), CPathFind::Find2NodesForCarCreation (0x452090),
// ThisNodeWillLeadIntoADeadEnd (0x44D310), CCarPathLink::OneWayLaneOffset (0x44DB00) and the
// distances of PossiblyRemoveVehicle (0x424F80), read in the gta_sa.exe 1.0 US disassembly.
// SA_CONTENT (the converted content folder) adds the checks on the real car nodes.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

void Put(std::vector<std::uint8_t>& bytes, std::uint32_t value, unsigned size = 4) {
    for (unsigned i = 0; i < size; ++i) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (i * 8)));
    }
}

// A straight two-way road of 21 car nodes along x at y = 100, 20 m apart, in area 36; one
// lane each way, the busiest traffic density.
constexpr unsigned kNodes = 21;
std::vector<std::uint8_t> Road() {
    constexpr unsigned links = 2 * kNodes - 2;
    std::vector<std::uint8_t> b;
    for (auto value : {kNodes, kNodes, 0u, links, links}) {
        Put(b, value);
    }
    unsigned base = 0;
    for (unsigned i = 0; i < kNodes; ++i) {
        const unsigned count = (i == 0 || i + 1 == kNodes) ? 1 : 2;
        Put(b, 0);
        Put(b, 0);
        Put(b, (10 + 20 * i) * 8, 2);
        Put(b, 100 * 8, 2);
        Put(b, 0, 2);
        Put(b, 32766, 2);
        Put(b, base, 2);
        Put(b, 36, 2);
        Put(b, i, 2);
        Put(b, 16, 1);
        Put(b, 1, 1);
        Put(b, 0xF0000u | count);
        base += count;
    }
    std::vector<unsigned> targets;
    for (unsigned i = 0; i < kNodes; ++i) {
        if (i > 0) targets.push_back(i - 1);
        if (i + 1 < kNodes) targets.push_back(i + 1);
    }
    for (unsigned target : targets) {
        // One navigation node per link, attached to the link's far node: one lane each way.
        Put(b, (10 + 20 * target) * 8, 2);
        Put(b, 100 * 8, 2);
        Put(b, 36, 2);
        Put(b, target, 2);
        Put(b, 0, 1);
        Put(b, 0, 1);
        Put(b, 0, 1);
        Put(b, 0x09, 1);
        Put(b, 0, 2);
    }
    for (unsigned target : targets) {
        Put(b, 36, 2);
        Put(b, target, 2);
    }
    for (unsigned i = 0; i < 192; ++i) Put(b, 0);
    for (unsigned i = 0; i < links; ++i) Put(b, (36u << 10) | i, 2);
    for (unsigned i = 0; i < links + 192; ++i) Put(b, i < links ? 20 : 0, 1);
    for (unsigned i = 0; i < links + 192; ++i) Put(b, 0, 1);
    return b;
}

void Basics() {
    sa::PathNavigationNode navi;
    navi.lanes = 0x09;
    navi.width = 32;
    Check(std::abs(sa::OneWayLaneOffset(navi) - (32 * 0.0115741f + 0.5f)) < 1e-6f,
          "two-way: half the median width plus half a lane");
    navi.lanes = 0x10;
    Check(sa::OneWayLaneOffset(navi) == -0.5f, "one way, two lanes: centred on the node");
    navi.lanes = 0x03;
    Check(sa::OneWayLaneOffset(navi) == -1.0f, "one way the other side, three lanes");
    Check(sa::CarCtrl::RemovalDistance(true, 0.f, 1.f) == 170.f, "on screen cars go beyond 170 m");
    Check(sa::CarCtrl::RemovalDistance(false, 0.f, 1.f) == 45.f, "off screen beyond 45 m");
    Check(sa::CarCtrl::RemovalDistance(true, -0.95f, 1.f) == 70.f, "looking straight down: 70 m");
    std::vector<sa::PopulationModel> models;
    std::vector<sa::VehicleModelLine> lines;
    sa::LoadVehicleModels("objs\nend\ncars\n400, landstal, landstal, car, LANDSTAL, LANDSTAL, null, richfamily, 10, 7, 0, 254, 0.768, 0.768, 0\n"
                          "481, bmx, bmx, bmx, BMX, BMX, bmx, bicycle, 10, 0, 0, 30, 0.6, 0.6, -1\n"
                          "449, tram, tram, train, TRAM, TRAM, null, ignore, 10, 0, 0\nend\n",
                          models, lines);
    Check(models.size() == 3 && models[0].id == 400 && models[0].vehicleClass == 2 && models[0].frequency == 10,
          "vehicles.ide: id, class and frequency");
    Check(models.size() == 3 && models[1].vehicleClass == 11 && lines[1].type == "bmx", "bicycle class and type");
    Check(models.size() == 3 && models[2].vehicleClass == -1 && models[2].frequency == 0, "ignore keeps frequency 0");
    sa::CarCtrl cars;
    sa::PopCycle cycle;
    Check(!cars.HasRoomForCar({}, cycle), "no popcycle cars, no room");

    // CWorld::ClearCarsFromArea (0x566610): inclusive on every axis.
    Check(sa::IsInClearCarsBox({10, 0, 5}, {0, 0, 0}, {10, 10, 10}), "the box keeps its edges");
    Check(!sa::IsInClearCarsBox({5, 5, 11}, {0, 0, 0}, {10, 10, 10}), "the height counts");
    Check(!sa::IsInClearCarsBox({std::nanf(""), 5, 5}, {0, 0, 0}, {10, 10, 10}), "a NaN position stays");
    // GenerateRandomCars (0x4341C0): no car while a cutscene runs, the start-up burst re-armed.
    cars.countDownToCarsAtStart = 0;
    sa::CarCreationInputs running;
    running.cutsceneRunning = true;
    const sa::TheZones zones;
    const sa::PopulationGroups groups;
    sa::PathFind paths;
    sa::CrtRandom random;
    int created = 0;
    created = cars.GenerateRandomCars(running, cycle, zones, groups, paths, {}, random,
        [](const sa::CarCreation&) { return true; });
    Check(created == 0 && cars.countDownToCarsAtStart == 2, "a cutscene stops car creation and re-arms the burst");
}

void SyntheticRoad() {
    sa::PathFind paths;
    if (!paths.LoadPathFindData(36, Road())) {
        Check(false, "synthetic road loads");
        return;
    }
    Check(sa::ThisNodeWillLeadIntoADeadEnd(paths, {36, 19}, {36, 18}), "the road ends after node 20");
    Check(sa::ThisNodeWillLeadIntoADeadEnd(paths, {36, 10}, {36, 9}), "an unbranched road ends ahead");
    sa::PathNodeAddress first, second;
    sa::CarCtrl::Find2NodesForCarCreation(paths, {211, 100, 0}, first, second, true);
    Check(first == sa::PathNodeAddress{36, 10}, "the closest node starts the walk");
    Check(second == sa::PathNodeAddress{36, 12}, "the second start is the closest node not linked to it");
    // The camera looks along +x: a sphere is visible when it is ahead of x = 210.
    sa::CarCreationWorld world;
    world.isSphereVisible = [](const sa::Vector3& point, float) { return point.x > 210.f; };
    world.isAreaClear = [](const sa::Vector3&, float) { return true; };
    const sa::Vector3 centre{210, 100, 0};
    int visible = 0, hidden = 0, refused = 0;
    for (std::uint32_t seed = 1; seed <= 400; ++seed) {
        sa::CarCtrl cars;
        sa::CrtRandom random(seed);
        const bool inFront = seed % 2 == 0;
        const auto coors = cars.GenerateCarCreationCoors2(paths, centre, 1.f, 0.f, 0.70710677f, inFront, 160.f, 38.f,
                                                          true, true, 1000, world, random);
        if (!coors) {
            ++refused;
            continue;
        }
        const float d = std::hypot(coors->point.x - centre.x, coors->point.y - centre.y);
        Check(std::abs(coors->point.y - 100.f) < 1e-3f, "the point is on the road");
        if (std::abs(d - 160.f) < 1e-3f) {
            ++visible;
            Check(coors->point.x > 210.f, "the far ring point is on screen");
            Check(inFront, "a point ahead only when asked for one in front");
        } else {
            Check(std::abs(d - 38.f) < 1e-3f, "otherwise on the near ring");
            Check(coors->point.x < 210.f, "the near ring point is off screen");
            Check(!inFront, "behind the camera only when asked for one behind");
            ++hidden;
        }
        const auto* a = paths.GetPathNode(coors->first);
        const auto* b = paths.GetPathNode(coors->second);
        Check(a && b && paths.These2NodesAreAdjacent(coors->first, coors->second), "the two nodes are linked");
        if (a && b) {
            const float x = a->Position().x + (b->Position().x - a->Position().x) * coors->fraction;
            Check(std::abs(x - coors->point.x) < 1e-3f, "the fraction runs from the first node to the second");
        }
    }
    Check(visible > 0 && hidden > 0, "both rings produce cars");
    std::cout << "synthetic road: " << visible << " visible, " << hidden << " hidden, " << refused << " refused\n";
}

bool LoadNodes(sa::PathFind& paths, const std::filesystem::path& content) {
    for (std::uint16_t area = 0; area < 64; ++area) {
        std::ifstream file(content / "paths" / ("nodes" + std::to_string(area) + ".dat"), std::ios::binary);
        if (!file) {
            return false;
        }
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
        if (!paths.LoadPathFindData(area, bytes)) {
            return false;
        }
    }
    return true;
}

void RealNodes() {
    const char* content = std::getenv("SA_CONTENT");
    if (!content) {
        std::cout << "SA_CONTENT not set: real car node checks skipped\n";
        return;
    }
    sa::PathFind paths;
    if (!LoadNodes(paths, content)) {
        Check(false, "content path nodes load");
        return;
    }
    sa::CarCreationWorld world;
    const sa::Vector3 centre{2495.f, -1665.f, 13.f};
    world.isSphereVisible = [&centre](const sa::Vector3& point, float) { return point.y > centre.y; };
    world.isAreaClear = [](const sa::Vector3&, float) { return true; };
    sa::CarCtrl cars;
    sa::CrtRandom random(11);
    int found = 0;
    for (std::uint32_t attempt = 0; attempt < 300; ++attempt) {
        const auto coors = cars.GenerateCarCreationCoors2(paths, centre, 0.f, 1.f, 0.70710677f, attempt % 2 == 0,
                                                          160.f, 38.f, true, false, attempt * 33, world, random);
        if (!coors) {
            continue;
        }
        ++found;
        const float d = std::hypot(coors->point.x - centre.x, coors->point.y - centre.y);
        Check((d > 120.f && d < 200.f) || (d > 20.f && d < 60.f), "Grove Street cars appear near a ring");
        const auto* node = paths.GetPathNode(coors->first);
        Check(node && !node->Water() && node->address.area < 64, "on a car node");
    }
    Check(found > 10, "Grove Street has car creation points");
    std::cout << "Grove Street: " << found << " of 300 attempts found a point\n";
}

// CCarCtrl's two vehicles of interest (bug 270: the cars the player left are kept 180 s).
void VehiclesOfInterestList() {
    sa::VehiclesOfInterest v;
    Check(!v.IsInteresting(7), "empty list");
    v.Register(7, 1000);
    v.Register(8, 2000);
    Check(v.IsInteresting(7) && v.IsInteresting(8), "two entries");
    v.Register(7, 3000);
    Check(v.times[0] == 3000 && v.cars[1] == 8, "a registered car refreshes its time");
    v.Register(9, 4000);
    Check(v.cars[1] == 9 && v.cars[0] == 7, "the oldest entry gives way");
    v.times = {5000, 5000};
    v.Register(10, 6000);
    Check(v.cars[0] == 10 && v.cars[1] == 9, "equal times: the first entry gives way");
    v.Remove(9);
    Check(!v.IsInteresting(9) && v.cars[1] == 0, "removed");
    v.Register(11, 6500);
    Check(v.cars[1] == 11, "an empty entry is taken first");
    // Prune: frame 19 of 64, z below 950, older than 180000 ms (strictly).
    v.cars = {1, 2};
    v.times = {1000, 1001};
    v.Prune(19, 181000, 0.f);
    Check(v.cars[0] == 1 && v.cars[1] == 2, "exactly 180000 ms is kept");
    v.Prune(18, 181001, 0.f);
    Check(v.cars[0] == 1, "only frames 19 mod 64 prune");
    v.Prune(19 + 64, 181001, 950.f);
    Check(v.cars[0] == 1, "z 950 does not prune");
    v.Prune(19 + 64, 181001, std::numeric_limits<float>::quiet_NaN());
    Check(v.cars[0] == 1, "a NaN z does not prune");
    v.Prune(19 + 128, 181001, 949.f);
    Check(v.cars[0] == 0 && v.cars[1] == 2, "the older entry goes");
    v.times[1] = 0xFFFFFFF0u;
    v.Prune(19, 200000, 0.f);
    Check(v.cars[1] == 0, "the time sum wraps as unsigned");
}

}

int main() {
    Basics();
    VehiclesOfInterestList();
    SyntheticRoad();
    RealNodes();
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "car population behaviour ok\n";
    return 0;
}
