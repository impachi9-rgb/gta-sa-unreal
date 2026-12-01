// CCarCtrl's ambient car creation, read in the gta_sa.exe 1.0 US disassembly: the head of
// GenerateOneRandomCar (0x430050), GenerateCarCreationCoors2 (0x424210),
// CPathFind::Find2NodesForCarCreation (0x452090 -> 0x156D150), the node search it calls
// (0x44FA30), ThisNodeWillLeadIntoADeadEnd (0x44D310 -> 0x1569F30),
// CCarPathLink::OneWayLaneOffset (0x44DB00) and the distances of PossiblyRemoveVehicle
// (0x424F80). gta-reversed served as the map of names (CarCtrl.cpp, PathFind.cpp,
// Streaming.cpp: GenerateRandomCars, StreamOneNewCar).
#include "CarCtrl.h"

#include "CarRails.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace sa {
namespace {

const PathNode* Node(const PathFind& paths, PathNodeAddress address) { return paths.GetPathNode(address); }
bool AreaLoaded(const PathFind& paths, std::uint16_t area) { return area < 64 && paths.Areas()[area].loaded; }
unsigned Density(const PathNode& node) { return (node.flags >> 16) & 15; }

float Distance2D(const Vector3& a, const Vector3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y;
    return std::sqrt(dy * dy + dx * dx);
}

// The navigation node of a node's link: CPathFind::m_pNaviLinks[area][baseLink + index].
const PathNavigationNode* Navigation(const PathFind& paths, const PathNode& node, unsigned link) {
    const auto& area = paths.Areas()[node.address.area];
    const std::size_t index = static_cast<std::size_t>(node.baseLink) + link;
    if (index >= area.navigationLinks.size()) {
        return nullptr;
    }
    const std::uint16_t address = area.navigationLinks[index];
    const unsigned naviArea = address >> 10, naviIndex = address & 0x3FF;
    if (!AreaLoaded(paths, static_cast<std::uint16_t>(naviArea)) ||
        naviIndex >= paths.Areas()[naviArea].navigation.size()) {
        return nullptr;
    }
    return &paths.Areas()[naviArea].navigation[naviIndex];
}

bool NavigationAreaLoaded(const PathFind& paths, const PathNode& node, unsigned link) {
    const auto& area = paths.Areas()[node.address.area];
    const std::size_t index = static_cast<std::size_t>(node.baseLink) + link;
    return index < area.navigationLinks.size() &&
           AreaLoaded(paths, static_cast<std::uint16_t>(area.navigationLinks[index] >> 10));
}

PathNodeAddress Link(const PathFind& paths, const PathNode& node, unsigned index) {
    return paths.Areas()[node.address.area].links[static_cast<std::size_t>(node.baseLink) + index];
}

constexpr float kHalfSqrt2 = 0.70710677f; // 0x3F34FDF4
constexpr float kNarrowCone = 0.85f;      // 0x3F59999A

}

void LoadVehicleModels(std::string_view ideText, std::vector<PopulationModel>& models,
                       std::vector<VehicleModelLine>& lines) {
    std::istringstream text{std::string(ideText)};
    std::string line;
    bool cars = false;
    while (std::getline(text, line)) {
        std::replace(line.begin(), line.end(), ',', ' ');
        std::istringstream row(line);
        std::string first;
        if (!(row >> first) || first[0] == '#') {
            continue;
        }
        std::string lower = first;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (lower == "cars") {
            cars = true;
            continue;
        }
        if (lower == "end") {
            cars = false;
            continue;
        }
        if (!cars) {
            continue;
        }
        // "%d %s %s %s %s %s %s %s %d %d %x ...": id, model, txd, type, handling, game name,
        // anims, class, frequency, flags, components.
        VehicleModelLine entry;
        std::string txd, handling, gameName, anims, vehicleClass;
        int frequency = 0;
        entry.id = std::atoi(first.c_str());
        if (!(row >> entry.name >> txd >> entry.type >> handling >> gameName >> anims >> vehicleClass >> frequency)) {
            continue;
        }
        static constexpr std::array<std::string_view, 12> kClasses{
            "normal", "poorfamily", "richfamily", "executive", "worker", "big",
            "taxi", "moped", "motorbike", "leisureboat", "workerboat", "bicycle"};
        const auto found = std::find(kClasses.begin(), kClasses.end(), vehicleClass);
        PopulationModel model;
        model.id = entry.id;
        model.name = entry.name;
        model.vehicleClass = found == kClasses.end() ? std::int8_t(-1) : std::int8_t(found - kClasses.begin());
        // CVehicleModelInfo::m_nFrq is set only for a class other than "ignore".
        model.frequency = found == kClasses.end() ? std::int16_t(0) : std::int16_t(frequency);
        model.onFootEligible = false;
        models.push_back(model);
        lines.push_back(entry);
    }
}

float OneWayLaneOffset(const PathNavigationNode& navigation) {
    const unsigned toward = navigation.lanes & 7, away = (navigation.lanes >> 3) & 7;
    if (toward == 0) {
        return 0.5f - static_cast<float>(away) * 0.5f;
    }
    if (away == 0) {
        return 0.5f - static_cast<float>(toward) * 0.5f;
    }
    // The path width byte / 16 / 5.4 (0.0115741), plus half a lane.
    return static_cast<float>(static_cast<std::uint8_t>(navigation.width)) * 0.0115741f + 0.5f;
}

bool ThisNodeWillLeadIntoADeadEnd(const PathFind& paths, PathNodeAddress start, PathNodeAddress previous) {
    const PathNode* current = Node(paths, start);
    const PathNode* before = Node(paths, previous);
    // The executable walks without a limit; a closed ring of single links would never end.
    for (int steps = 0; current && steps < 65536; ++steps) {
        const PathNode* next = nullptr;
        for (unsigned i = 0; i < current->NumLinks(); ++i) {
            const PathNodeAddress address = Link(paths, *current, i);
            if (!AreaLoaded(paths, address.area)) {
                continue;
            }
            const PathNode* linked = Node(paths, address);
            if (!linked || linked == before) {
                continue;
            }
            const unsigned type = (linked->flags >> 20) & 15;
            if (type >= 1 && type <= 10) {
                continue;
            }
            if (next) {
                return false;
            }
            next = linked;
        }
        if (!next) {
            return true;
        }
        before = current;
        current = next;
    }
    return true;
}

bool CarCtrl::HasRoomForCar(const CarCreationInputs& in, const PopCycle& cycle) const {
    const std::int32_t total = numRandomCars + numFireTrucksOnDuty + numAmbulancesOnDuty + numMissionCars +
                               numLawEnforcerCars;
    float multiplier = in.carDensityMultiplier;
    if (in.fewerCars) {
        multiplier *= 0.6f;
    }
    // CPopulation::FindCarMultiplierMotorway (0x611B60).
    const float motorway = in.moreCarsAndFewerPeds ? 1.7f : 1.0f;
    const float cars = static_cast<float>(total);
    if (!(motorway * static_cast<float>(kMaxNumberOfCarsInUse) * multiplier > cars)) {
        return false;
    }
    const auto& state = cycle.State();
    const float popcycle = ((state.otherCars + state.copCars) + state.gangCars) + state.dealerCars;
    return motorway * popcycle * multiplier > cars;
}

void CarCtrl::Find2NodesForCarCreation(PathFind& paths, const Vector3& point, PathNodeAddress& first,
                                       PathNodeAddress& second, bool avoidSwitchedOff) {
    // The node search (0x44FA30): the four closest car nodes, each found with the marked ones
    // skipped and then marked.
    std::array<PathNodeAddress, 4> closest{};
    PathClosestOptions options;
    options.type = PathType::Vehicle;
    options.maxDistance = 999999.875f;
    options.avoidSwitchedOff = avoidSwitchedOff;
    for (int i = 0; i < 4; ++i) {
        PathNodeAddress lastFound;
        closest[i] = paths.FindNthNodeClosestToCoors(point, options, i, &lastFound);
        if (!closest[i].IsValid()) {
            break;
        }
    }
    if (!closest[0].IsValid()) {
        first = second = closest[0];
        return;
    }
    first = closest[0];
    for (int i = 1; i < 4; ++i) {
        if (closest[i].IsValid() && !paths.These2NodesAreAdjacent(closest[0], closest[i])) {
            second = closest[i];
            return;
        }
    }
}

std::optional<CarCtrl::Coors> CarCtrl::GenerateCarCreationCoors2(
    PathFind& paths, const Vector3& centre, float directionX, float directionY, float threshold, bool inFront,
    float visibleDist, float invisibleDist, bool safeNodes, bool noWater, std::uint32_t timeInMs,
    const CarCreationWorld& world, CrtRandom& random) {
    // The start nodes are found again every 5 s or 10 m.
    if (Distance2D(centre, nodesCentre_) > 10.0f || timeInMs > nodesTime_) {
        Find2NodesForCarCreation(paths, centre, nodes_[0], nodes_[1], true);
        Find2NodesForCarCreation(paths, centre, nodes_[2], nodes_[3], false);
        nodesTime_ = timeInMs + 5000;
        nodesCentre_ = centre;
    }
    PathNodeAddress current;
    if ((random.Next() & 15) == 4 && !noWater) {
        // One attempt in sixteen starts from the closest water node within 50 m, 1.5 times
        // further out.
        PathClosestOptions water;
        water.type = PathType::Vehicle;
        water.maxDistance = 50.0f;
        water.avoidSwitchedOff = false;
        water.boatsOnly = true;
        current = paths.FindNodeClosestToCoors(centre, water);
        visibleDist *= 1.5f;
    } else if (random.Next() & 3) {
        current = safeNodes ? nodes_[0] : nodes_[2];
    } else {
        current = safeNodes ? nodes_[1] : nodes_[3];
    }
    if (current.area == 0xFFFF || !AreaLoaded(paths, current.area)) {
        return std::nullopt;
    }
    std::array<PathNodeAddress, 30> visited{};
    visited[0] = current;
    int count = 1;
    float walked = 0.0f;
    while (walked < 230.0f) {
        if (!AreaLoaded(paths, current.area)) {
            return std::nullopt;
        }
        const PathNode& node = *Node(paths, current);
        const int links = static_cast<int>(node.NumLinks());
        if (links == 0) {
            return std::nullopt;
        }
        const int start = static_cast<int>(random.Next()) % links;
        const bool forwards = ((random.Next() >> 4) & 1) != 0;
        bool advanced = false;
        for (int i = 0, back = start + links; i < links; ++i, --back) {
            const int index = (forwards ? i + start : back) % links;
            const PathNodeAddress address = Link(paths, node, static_cast<unsigned>(index));
            if (!AreaLoaded(paths, address.area) || !NavigationAreaLoaded(paths, node, static_cast<unsigned>(index))) {
                continue;
            }
            if (std::find(visited.begin(), visited.begin() + count, address) != visited.begin() + count) {
                continue;
            }
            const PathNode& linked = *Node(paths, address);
            const Vector3 a = node.Position(), b = linked.Position();
            const float distA = Distance2D(centre, a), distB = Distance2D(centre, b);
            const bool switchedOff = (linked.flags & 0x20) != 0 || (node.flags & 0x20) != 0;
            std::optional<float> fraction;
            Vector3 point{};
            if (!(switchedOff && safeNodes)) {
                // The point where the link crosses a ring: each end weighted by how far the
                // other end is from the ring.
                const auto crossing = [&](float ring) -> std::optional<float> {
                    const float fromB = distB - ring, fromA = distA - ring;
                    if (fromB * fromA > 0.0f) {
                        return std::nullopt;
                    }
                    const float weightA = std::abs(fromB), weightB = std::abs(fromA);
                    const float inverse = 1.0f / (weightA + weightB);
                    point = {(b.x * weightB + a.x * weightA) * inverse, (b.y * weightB + a.y * weightA) * inverse,
                             (b.z * weightB + a.z * weightA) * inverse};
                    return inverse * weightB;
                };
                if ((fraction = crossing(visibleDist)) && !world.isSphereVisible(point, 5.0f)) {
                    fraction.reset();
                }
                if (!fraction && (fraction = crossing(invisibleDist)) && world.isSphereVisible(point, 5.0f)) {
                    fraction.reset();
                }
                // A link that climbs more than half its length is no place for a car.
                const float length = Distance2D(a, b);
                if (fraction && length * 0.5f < std::abs(b.z - a.z)) {
                    fraction.reset();
                }
            }
            if (fraction) {
                Coors result;
                result.point = point;
                if (random.Next() & 8) {
                    result.first = current;
                    result.second = address;
                    result.fraction = *fraction;
                } else {
                    result.first = address;
                    result.second = current;
                    result.fraction = 1.0f - *fraction;
                }
                const PathNode& to = *Node(paths, result.second);
                if ((to.flags & 0x10) != 0 && safeNodes &&
                    ThisNodeWillLeadIntoADeadEnd(paths, result.second, result.first)) {
                    return std::nullopt;
                }
                const float dx = point.x - centre.x, dy = point.y - centre.y;
                const float inverse = 1.0f / std::sqrt(dx * dx + dy * dy);
                const float dot = inverse * dy * directionY + inverse * dx * directionX;
                if (inFront ? !(dot > threshold) : dot > threshold) {
                    return std::nullopt;
                }
                return result;
            }
            // Walk on along this link.
            current = address;
            visited[count++] = address;
            walked += Distance2D(a, b);
            advanced = true;
            break;
        }
        if (!advanced || count >= 30) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

std::optional<CarCreation> CarCtrl::GenerateOneRandomCar(const CarCreationInputs& in, const PopCycle& cycle,
                                                         const TheZones& zones, const PopulationGroups& groups,
                                                         PathFind& paths, const CarCreationWorld& world,
                                                         CrtRandom& random) {
    if (!HasRoomForCar(in, cycle)) {
        return std::nullopt;
    }
    // 0x43016A: a police car for the wanted level instead of CCarCtrl::ChooseModel (0x424CE0),
    // whose police classes (13, 24) are refused while wanted; then the riot police (0x430263).
    police::PoliceCarGeneration generation = in.police;
    generation.numLawEnforcerCars = numLawEnforcerCars;
    generation.lastTimePoliceCarCreated = lastTimePoliceCarCreated;
    generation.timeInMs = in.timeInMs;
    PoliceCarInputs policeModel = in.selection.police;
    policeModel.ignoreCopBike = false;  // ChoosePoliceCarModel(false)
    PopulationSelection choice;
    if (police::GeneratePoliceCarNow(generation)) {
        choice = {true, 13, groups.ChoosePoliceCarModel(policeModel, random)};
    } else {
        choice = cycle.ChooseCarModel(zones, groups, in.selection, random);
        if (!choice.success || choice.model < 0 || police::RejectRandomPoliceClass(choice.type, generation.wantedLevel)) {
            return std::nullopt;
        }
    }
    if (police::RiotPoliceCar(in.laRiotsActiveHere, in.noRiotCops, random)) {
        choice = {true, 13, groups.ChoosePoliceCarModel(policeModel, random)};
    }
    // The direction the car should appear in: anywhere when the camera looks straight down;
    // ahead of (or beside and behind) a moving player vehicle by the frame counter; else
    // ahead of or away from the camera on alternate frames.
    float directionX = in.cameraFrontXNorm, directionY = in.cameraFrontYNorm;
    float threshold = kHalfSqrt2;
    bool inFront = true;
    if (in.cameraFrontZ < -0.9f) {
        directionX = directionY = kHalfSqrt2;
        threshold = -1.0f;
    } else {
        bool camera = true;
        if (in.playerVehicleMoveSpeed) {
            const float speed = std::sqrt(in.playerVehicleMoveSpeed->y * in.playerVehicleMoveSpeed->y +
                                          in.playerVehicleMoveSpeed->x * in.playerVehicleMoveSpeed->x);
            if (speed > 0.1f) {
                camera = false;
                const float inverse = 1.0f / speed;
                directionX = in.playerVehicleMoveSpeed->x * inverse;
                directionY = in.playerVehicleMoveSpeed->y * inverse;
                // Jump tables 0x431F3C (faster than 0.4) and 0x431F4C.
                const unsigned slot = in.frameCounter & 3;
                const bool fast = speed > 0.4f;
                const int kind = fast ? (slot < 2 ? 0 : slot == 2 ? 1 : 2) : (slot == 0 ? 0 : slot == 1 ? 1 : 2);
                threshold = kind == 0 ? kNarrowCone : kHalfSqrt2;
                inFront = kind != 2;
            }
        }
        if (camera) {
            inFront = (in.frameCounter & 1) == 0;
        }
    }
    const auto coors = GenerateCarCreationCoors2(paths, in.playerCentre, directionX, directionY, threshold, inFront,
                                                 in.generationDistMultiplier * 160.0f, 38.0f, true, false,
                                                 in.timeInMs, world, random);
    if (!coors) {
        return std::nullopt;
    }
    const PathNode& from = *Node(paths, coors->first);
    const PathNode& to = *Node(paths, coors->second);
    // The traffic density of the quieter end against a random 0..15.
    if (static_cast<unsigned>(random.Next() & 15) > std::min(Density(from), Density(to))) {
        return std::nullopt;
    }
    // A water node would make a boat; boats are not created here.
    if (from.Water()) {
        return std::nullopt;
    }
    if (world.isAreaClear && !world.isAreaClear(coors->point, 8.0f)) {
        return std::nullopt;
    }
    // The lanes towards `to` on the navigation node of the link.
    unsigned link = 0;
    while (link < from.NumLinks() && Link(paths, from, link) != coors->second) {
        ++link;
    }
    const PathNavigationNode* navigation = Navigation(paths, from, link);
    if (!navigation) {
        return std::nullopt;
    }
    const std::int32_t lanes = navigation->attachedTo == coors->second ? (navigation->lanes & 7)
                                                                        : ((navigation->lanes >> 3) & 7);
    // A coach (437) or bus (431) needs more than one lane; a bicycle (vehicle type BMX) keeps
    // to single-lane roads.
    if (lanes <= 1 ? choice.model == 437 || choice.model == 431
                   : std::find(bmxModels.begin(), bmxModels.end(), choice.model) != bmxModels.end()) {
        return std::nullopt;
    }
    if (lanes == 0) {
        return std::nullopt;
    }
    CarCreation car;
    car.model = choice.model;
    car.type = choice.type;
    car.linkPoint = coors->point;
    car.from = coors->first;
    car.to = coors->second;
    car.fraction = coors->fraction;
    car.lanes = lanes;
    // The CAutoPilot of the new car (its constructor's lane-change counter, then the cruise
    // speed of the car type: civilians 13..21, type 3 18..27, type 1 10..15, three quarters
    // for vehicles longer than 10 m and type 5). The order of these rand() calls against the
    // vehicle constructors' own is not reproduced.
    AutoPilot& pilot = car.pilot;
    pilot.laneChangeCounter = static_cast<std::uint8_t>(random.Next() % 8 + 2);
    const auto inRange = [&random](float low, float high) {
        return low + (high - low) * (static_cast<float>(random.Next()) * (1.0f / 32767.0f));
    };
    if (choice.type == 13) {
        // 0x43080B, a police car: cruising at 18..24 without stars, else the chase speed and
        // mission of the wanted level (a bike: 43) in style 2. The FBI Rancher (490) gets colours 0.
        pilot.tempAction = 0;
        if (generation.wantedLevel == 0) {
            pilot.cruiseSpeed = static_cast<std::uint8_t>(static_cast<int>(inRange(18.0f, 24.0f)));
            pilot.drivingStyle = DrivingStyle::StopForCars;
            pilot.mission = 1;
        } else {
            const float maxVelocity = world.modelMaxVelocity ? world.modelMaxVelocity(choice.model) : 0.0f;
            pilot.cruiseSpeed = static_cast<std::uint8_t>(
                police::FindPoliceCarSpeedForWantedLevel(generation.wantedLevel, maxVelocity, random));
            const bool bike = world.modelIsBike && world.modelIsBike(choice.model);
            pilot.mission = bike ? police::FindPoliceBikeMissionForWantedLevel()
                                 : police::FindPoliceCarMissionForWantedLevel(generation.wantedLevel, random);
            pilot.drivingStyle = static_cast<DrivingStyle>(2);
        }
    } else {
        int cruise = static_cast<int>(inRange(13.0f, 21.0f));
        if (choice.type == 3) {
            cruise = static_cast<int>(inRange(18.0f, 27.0f));
        } else if (choice.type == 1) {
            cruise = static_cast<int>(inRange(10.0f, 15.0f));
        }
        if ((world.modelLength && world.modelLength(choice.model) > 10.0f) || choice.type == 5) {
            cruise = (cruise * 3) / 4;
        }
        pilot.cruiseSpeed = static_cast<std::uint8_t>(cruise);
        pilot.drivingStyle = DrivingStyle::StopForCars;
        pilot.mission = 1;
        pilot.tempAction = 0;
    }
    pilot.currentNode = coors->first;
    pilot.nextNode = coors->second;
    pilot.nextNavi = CarAI::NaviBetween(paths, coors->first, coors->second);
    pilot.nextDirection = static_cast<std::int8_t>(
        (coors->first.area != coors->second.area ? coors->first.area < coors->second.area
                                                 : coors->first.node < coors->second.node) ? -1 : 1);
    car.lane = static_cast<std::int32_t>(random.Next()) % lanes;
    pilot.currentLane = pilot.nextLane = static_cast<std::int8_t>(car.lane);
    // The link behind: another link of the node left, chosen at random.
    if (from.NumLinks() == 1) {
        return std::nullopt;
    }
    // The exe draws until it finds one; a node whose links all share one navigation node
    // would never end, so the attempts stop after 64.
    for (int attempt = 0;; ++attempt) {
        if (attempt == 64) {
            return std::nullopt;
        }
        const unsigned index = static_cast<unsigned>(random.Next()) % from.NumLinks();
        const NaviAddress behind = paths.Areas()[from.address.area].navigationLinks[static_cast<std::size_t>(from.baseLink) + index];
        if (behind == pilot.nextNavi) {
            continue;
        }
        if (!CarAI::Navigation(paths, behind)) {
            return std::nullopt;
        }
        pilot.currentNavi = behind;
        const PathNodeAddress other = Link(paths, from, index);
        pilot.currentDirection = static_cast<std::int8_t>(
            (other.area != coors->first.area ? other.area < coors->first.area : other.node < coors->first.node) ? -1 : 1);
        break;
    }
    const Vector3 a = from.Position(), b = to.Position();
    float fx = b.x - a.x, fy = b.y - a.y;
    const float length = std::sqrt(fy * fy + fx * fx);
    if (length > 0.0f) {
        fx /= length;
        fy /= length;
    } else {
        fx = 1.0f;
        fy = 0.0f;
    }
    car.forward = {fx, fy, 0.0f};
    // 0x430943: the place between the nodes keeps half the model's length and 1 m from both
    // (the middle on a link too short for that). The one car in 200 (one bike in 50) that the
    // exe starts at the far node for the vehicles it tows or follows (0x430909, 0x431D7D) is
    // not made.
    float between = coors->fraction;
    const float margin = (world.modelLength ? world.modelLength(choice.model) : 0.0f) * 0.5f + 1.0f;
    if (length * 0.5f < margin) {
        between = 0.5f;
    } else {
        const float least = margin / length;
        if (!(between > least)) {
            between = least;
        }
        if (!(between < 1.0f - least)) {
            between = 1.0f - least;
        }
    }
    // 0x430C80..0x4315CB: the car on the curve between the points of its two links, 2 m back
    // along the line of the nodes (0x431644), at the height between the nodes; the host looks
    // for the ground there (0x431719). It starts on rails (STATUS_SIMPLE, 0x431935) with the
    // speed of the curve.
    Vector3 curvePoint{}, curveSpeed{};
    const bool bmx = std::find(bmxModels.begin(), bmxModels.end(), choice.model) != bmxModels.end();
    if (!CarRails::PlaceNewCar(paths, coors->point, between, choice.model, bmx, pilot, in.timeInMs, random, curvePoint,
                               curveSpeed)) {
        return std::nullopt;
    }
    pilot.maxTrafficSpeed = pilot.speed;
    pilot.onRails = true;
    const Vector3 back{a.x - b.x, a.y - b.y, a.z - b.z};
    const float backScale = 2.0f / std::sqrt(back.x * back.x + back.y * back.y + back.z * back.z);
    car.position = {curvePoint.x + back.x * backScale, curvePoint.y + back.y * backScale,
                    (1.0f - between) * a.z + between * b.z};
    car.moveSpeed = {curveSpeed.x / 60.0f, curveSpeed.y / 60.0f, curveSpeed.z / 60.0f};
    // The car as it stands (0x43199D..0x431BB1): one in view appears only in the ring of 150 to
    // 170 m from the player and 120 m from the camera, one out of view within the 45 m beyond
    // which PossiblyRemoveVehicle would take it away again; its bounding sphere touches no
    // vehicle or ped; and it closes in on the player (its speed along the road against
    // FindPlayerSpeed). With the camera looking straight down a car in view is never kept and
    // one out of view at any distance.
    const bool lookingDown = in.cameraFrontZ < -0.9f;
    const float radius = world.modelRadius ? world.modelRadius(choice.model) : 0.0f;
    const float dx = car.position.x - in.playerCentre.x, dy = car.position.y - in.playerCentre.y;
    const float distance = std::sqrt(dy * dy + dx * dx);
    if (world.isSphereVisible && world.isSphereVisible(car.position, radius)) {
        if (in.generationDistMultiplier * 170.0f < distance || in.generationDistMultiplier * 150.0f > distance) {
            return std::nullopt;
        }
        if (in.cameraPosition) {
            const float cx = car.position.x - in.cameraPosition->x, cy = car.position.y - in.cameraPosition->y;
            if (in.generationDistMultiplier * 120.0f > std::sqrt(cy * cy + cx * cx)) {
                return std::nullopt;
            }
        }
        if (lookingDown || choice.model == 0x1E4) {
            return std::nullopt;
        }
    } else if (45.0f < distance && !lookingDown) {
        return std::nullopt;
    }
    if (world.modelRadius && world.isAreaClear && !world.isAreaClear(car.position, radius)) {
        return std::nullopt;
    }
    const float closing = (car.moveSpeed.x - in.playerSpeed.x) * dx + (car.moveSpeed.y - in.playerSpeed.y) * dy;
    if (!(closing < 0.0f)) {
        return std::nullopt;
    }
    return car;
}

bool IsInClearCarsBox(const Vector3& p, const Vector3& min, const Vector3& max) {
    return min.x <= p.x && p.x <= max.x && min.y <= p.y && p.y <= max.y && min.z <= p.z && p.z <= max.z;
}

int CarCtrl::GenerateRandomCars(const CarCreationInputs& in, const PopCycle& cycle, const TheZones& zones,
                                const PopulationGroups& groups, PathFind& paths, const CarCreationWorld& world,
                                CrtRandom& random, const std::function<bool(const CarCreation&)>& create) {
    int created = 0;
    // 0x4341C0: while a cutscene runs no car is made, and the start-up burst is armed again.
    if (in.cutsceneRunning) {
        countDownToCarsAtStart = 2;
        return created;
    }
    if (numRandomCars >= 45) {
        return created;
    }
    const auto attempt = [&]() {
        if (auto car = GenerateOneRandomCar(in, cycle, zones, groups, paths, world, random); car && create(*car)) {
            ++numRandomCars;
            ++created;
            if (car->type == 13) {
                // 0x431C4B, and CVehicle::ChangeLawEnforcerState(true) (0x431EFB) for 13 and 24.
                lastTimePoliceCarCreated = in.timeInMs;
            }
            if (car->type == 13 || car->type == 24) {
                ++numLawEnforcerCars;
            }
        }
    };
    if (countDownToCarsAtStart) {
        if (--countDownToCarsAtStart == 0) {
            for (int i = 0; i < 100; ++i) {
                attempt();
            }
        }
    } else {
        attempt();
        attempt();
    }
    return created;
}

float CarCtrl::RemovalDistance(bool onScreen, float cameraFrontZ, float generationDistMultiplier) {
    float distance = onScreen ? generationDistMultiplier * 170.0f : 45.0f;
    if (cameraFrontZ < -0.9f) {
        distance = 70.0f;
    }
    return distance;
}

bool CarCtrl::StuckCarIsRemoved(const AutoPilot& pilot, std::uint32_t timeInMs, bool onScreen,
                                float distanceToPlayer, bool stopsForLight) {
    if (pilot.tempAction == 12 ||
        (pilot.drivingStyle != DrivingStyle::StopForCars && pilot.drivingStyle != DrivingStyle::StopForCarsIgnoreLights)) {
        return false;
    }
    if (!(timeInMs - pilot.timeSwitchedToRealPhysics > 5000) || timeInMs == 0 || onScreen) {
        return false;
    }
    return distanceToPlayer > 22.0f && !stopsForLight;
}

int CheatCarGroup(const CarThemeCheats& c) {
    if (c.beachParty) return 4;
    if (c.countrysideInvasion) return 3;
    if (c.allCarsAreShit) return 30;
    if (c.allCarsAreGreat) return 31;
    if (c.ninja) return 32;
    if (c.funhouse) return 33;
    return -1;
}

bool CarGroupHasModel(const PopulationGroups& groups, int group, int model) {
    const auto* row = groups.CarGroup(static_cast<unsigned>(group));
    if (row == nullptr) {
        return false;
    }
    for (int i = 0; i < static_cast<std::int16_t>(row->count); ++i) {
        if (row->models[static_cast<std::size_t>(i)] == model) {
            return true;
        }
    }
    return false;
}

void VehiclesOfInterest::Register(std::uint32_t car, std::uint32_t timeInMs) {
    for (std::size_t i = 0; i < cars.size(); ++i) {
        if (cars[i] == car) {
            times[i] = timeInMs;
            return;
        }
    }
    for (std::size_t i = 0; i < cars.size(); ++i) {
        if (cars[i] == 0) {
            cars[i] = car;
            times[i] = timeInMs;
            return;
        }
    }
    // The oldest time among the occupied entries (strictly less: the first of equal ones);
    // entry 0 when none is below 0xFFFFFFFF.
    std::uint32_t oldest = 0xFFFFFFFFu;
    std::size_t chosen = 0;
    for (std::size_t i = 0; i < cars.size(); ++i) {
        if (cars[i] != 0 && times[i] < oldest) {
            oldest = times[i];
            chosen = i;
        }
    }
    cars[chosen] = car;
    times[chosen] = timeInMs;
}

bool VehiclesOfInterest::IsInteresting(std::uint32_t car) const {
    for (const std::uint32_t kept : cars) {
        if (kept == car) {
            return true;
        }
    }
    return false;
}

void VehiclesOfInterest::Remove(std::uint32_t car) {
    for (std::uint32_t& kept : cars) {
        if (kept == car) {
            kept = 0;
        }
    }
}

void VehiclesOfInterest::Prune(std::uint32_t frameCounter, std::uint32_t timeInMs, float playerZ) {
    if ((frameCounter & 0x3Fu) != 0x13u || !(playerZ < 950.0f)) {
        return;
    }
    for (std::size_t i = 0; i < cars.size(); ++i) {
        if (cars[i] != 0 && times[i] + 180000u < timeInMs) {
            cars[i] = 0;
        }
    }
}

std::int32_t StreamOneNewCar(const PopCycle& cycle, const TheZones& zones, const PopulationGroups& groups,
                             CrtRandom& random, int cheatGroup) {
    if (cheatGroup >= 0) {
        return groups.ChooseCarModelToLoad(static_cast<unsigned>(cheatGroup), random); // 0x1563CBB
    }
    const int group = cycle.PickARandomGroupOfOtherPeds(zones, random);
    if (group < 0) {
        return -1;
    }
    return groups.ChooseCarModelToLoad(static_cast<unsigned>(group), random);
}

}
