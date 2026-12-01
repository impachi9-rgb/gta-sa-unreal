#include "CarAI.h"
#include "CarCtrl.h"
#include "PedWander.h"
#include "VehiclePhysics.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

// Expectations from CCarCtrl's cruising AI read in the gta_sa.exe 1.0 US disassembly
// (SteerAICarWithPhysicsFollowPath 0x434900, PickNextNodeRandomly 0x42DE80,
// FindPathDirection 0x422090, SlowCarDownForOtherCar 0x42D0E0, TestCollisionBetween2MovingRects
// 0x425B30) and CTrafficLights / FindMaxSteerAngle / FindSpeedMultiplier (gta-reversed). A
// kinematic stand-in for the automobile physics checks that the controls follow the lane;
// SA_CONTENT adds a drive over the real car nodes of downtown Los Santos (Grove Street's own roads are switched off for traffic, so its cars only appear on the far ring).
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

// A straight two-way road of 21 car nodes along x at y = 100, 20 m apart, in area 36, one
// lane each way; one navigation node per link at its middle, pointing from the higher node
// address to the lower and attached to the lower: the executable gives a car going from a
// lower to a higher address the sign -1.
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
    struct Link { unsigned from, to; };
    std::vector<Link> order;
    for (unsigned i = 0; i < kNodes; ++i) {
        if (i > 0) order.push_back({i, i - 1});
        if (i + 1 < kNodes) order.push_back({i, i + 1});
    }
    for (const Link& link : order) {
        const unsigned low = std::min(link.from, link.to);
        Put(b, (20 + 20 * low) * 8, 2);
        Put(b, 100 * 8, 2);
        Put(b, 36, 2);
        Put(b, low, 2);
        Put(b, static_cast<std::uint8_t>(-100), 1);
        Put(b, 0, 1);
        Put(b, 0, 1);
        Put(b, 0x09, 1);
        Put(b, 0, 2);
    }
    for (const Link& link : order) {
        Put(b, 36, 2);
        Put(b, link.to, 2);
    }
    for (unsigned i = 0; i < 192; ++i) Put(b, 0);
    for (unsigned i = 0; i < links; ++i) Put(b, (36u << 10) | i, 2);
    for (unsigned i = 0; i < links + 192; ++i) Put(b, i < links ? 20 : 0, 1);
    for (unsigned i = 0; i < links + 192; ++i) Put(b, 0, 1);
    return b;
}

void Basics() {
    Check(sa::LightForCars1(0) == 0 && sa::LightForCars1(2 * 5500) == 1 && sa::LightForCars1(2 * 7000) == 2,
          "lights 1: green 10 s, amber 2 s, red");
    Check(sa::LightForCars2(0) == 2 && sa::LightForCars2(2 * 7000) == 0 && sa::LightForCars2(2 * 11500) == 1,
          "lights 2: red while 1 shows, then green and amber");
    Check(sa::LightForCars1(2 * 7000, true) == 0 && sa::LightForCars2(0, true) == 0,
          "GreenLights (0x96914E): both lights green");
    Check(sa::CarAI::FindMaxSteerAngle({0, 0, 0}) == 0.7f, "steering limit 0.7 at rest");
    Check(std::abs(sa::CarAI::FindMaxSteerAngle({0.6f, 0, 0}) - 0.3f) < 1e-6f, "0.9 - speed in between");
    Check(sa::CarAI::FindMaxSteerAngle({2, 0, 0}) == 0.2f, "and at least 0.2");
    Check(sa::CarAI::FindSpeedMultiplier(0.2f, 0.4f, 1.2f, 0.4f) == 1.0f, "no slowing for a slight bend");
    Check(std::abs(sa::CarAI::FindSpeedMultiplier(-0.8f, 0.4f, 1.2f, 0.4f) - 0.7f) < 1e-6f, "halfway: 0.7");
    Check(sa::CarAI::FindSpeedMultiplier(3.0f, 0.4f, 1.2f, 0.4f) == 0.4f, "sharp: the minimum");
    sa::PathNavigationNode navi;
    navi.position = {800, 800};
    navi.direction = {100, 0};
    navi.lanes = 0x09;
    navi.width = 0;
    const sa::Vector3 right = sa::CarAI::LanePoint(navi, 1, 0, false);
    Check(std::abs(right.x - 100.f) < 1e-4f && std::abs(right.y - (100.f - 2.7f)) < 1e-4f,
          "lane 0 of a two-way road: half a lane right of the link going +x");
    const sa::Vector3 left = sa::CarAI::LanePoint(navi, -1, 0, false);
    Check(std::abs(left.y - (100.f + 2.7f)) < 1e-4f, "the other direction keeps right too");
    // A car 10 m behind another, closing at 20 m/s: the corners meet when the gap closes.
    const float time = sa::CarAI::TestCollisionBetween2MovingRects({0, -10, 0}, {0, 1, 0}, {1, 2, 0}, {0, 0, 0},
                                                                   {0, 1, 0}, {-1, -2, 0}, {1, 2, 0}, 0.f, 20.f);
    Check(std::abs(time - 0.3f) < 1e-4f, "front corners reach the box after (10 - 2 - 2) / 20 s");
    Check(sa::CarAI::TestCollisionBetween2MovingRects({5, -10, 0}, {0, 1, 0}, {1, 2, 0}, {0, 0, 0}, {0, 1, 0},
                                                      {-1, -2, 0}, {1, 2, 0}, 0.f, 20.f) == 1.0f,
          "a car in the next lane is passed");
    sa::CarAIState car;
    car.position = {0, -6, 0};
    car.boxMin = {-1, -2, -0.5f};
    car.boxMax = {1, 2, 0.5f};
    sa::TrafficCar stopped;
    stopped.id = 2;
    stopped.boxMin = car.boxMin;
    stopped.boxMax = car.boxMax;
    sa::AutoPilot pilot;
    float maxSpeed = 15.f;
    sa::CarAI::SlowCarDownForOtherCar(stopped, car, pilot, maxSpeed, 15.f, 1000);
    Check(maxSpeed <= 1.f, "a stopped car 2 m ahead: crawl (collision within 3 / cruise)");
    stopped.position = {0, 20, 0};
    maxSpeed = 15.f;
    sa::CarAI::SlowCarDownForOtherCar(stopped, car, pilot, maxSpeed, 15.f, 1000);
    Check(std::abs(maxSpeed - 0.8f * 0.769231f * 15.f) < 1e-3f, "one 26 m ahead: (1 - 0.2) / 1.3 of cruise");
    stopped.position = {0, -20, 0};
    maxSpeed = 15.f;
    sa::CarAI::SlowCarDownForOtherCar(stopped, car, pilot, maxSpeed, 15.f, 1000);
    Check(maxSpeed == 15.f, "one behind does not count");
}

// Bug 8: a script car (a mission car or one played back from a recording) driving in the
// oncoming lane is a vehicle of the sector lists like any other: SlowCarDownForCarsSectorList
// (0x432420) only skips the car itself and vehicles without bUsesCollision.
sa::VehiclePhysicsState ScriptCar(sa::Vector3 position, sa::Vector3 forward, sa::Vector3 moveSpeed) {
    sa::VehiclePhysicsState s;
    s.matrix.position = position;
    s.matrix.forward = forward;
    s.matrix.right = {forward.y, -forward.x, 0.f};
    s.moveSpeed = moveSpeed;
    s.collision.boxMin = {-1.f, -2.5f, -0.6f};
    s.collision.boxMax = {1.f, 2.5f, 0.8f};
    s.collision.sphereCentre = {0.f, 0.f, 0.1f};
    s.status = 3;   // under its task's physics; a playback car keeps another status, it is no test here
    return s;
}

void ScriptCarsInTraffic() {
    sa::CarAIState car;
    car.id = 1;
    car.position = {0.f, 0.f, 0.f};
    car.boxMin = {-1.f, -2.5f, -0.6f};
    car.boxMax = {1.f, 2.5f, 0.8f};
    car.moveSpeed = {0.f, 0.25f, 0.f};
    sa::AutoPilot pilot;
    pilot.cruiseSpeed = 15;
    pilot.timeSwitchedToRealPhysics = 99000;   // both moving: the 15 s nose-to-nose rule stays out
    // Coming at 18 m/s along this car's lane, 12 m ahead: the drivers' box of +-14 m holds it.
    sa::VehiclePhysicsState script = ScriptCar({0.3f, 12.f, 0.f}, {0.f, -1.f, 0.f}, {0.f, -0.3f, 0.f});
    std::vector<sa::TrafficCar> cars{sa::TrafficCarFromVehicle(script, 7, 99000, false)};
    sa::CarAIInputs in;
    in.timeInMs = 100000;
    in.cars = cars;
    const float seen = sa::CarAI::FindMaximumSpeedForThisCarInTraffic(car, pilot, in);
    Check(seen < 1.f, "a script car head-on in the lane 12 m ahead stops a car that stops for cars");
    Check(cars[0].boundCentre && std::abs(cars[0].boundCentre->z - 0.1f) < 1e-6f && cars[0].isVehicle,
          "its bound centre is the collision sphere's in the world, and it is a vehicle");
    script.entityFlags &= ~sa::VehicleEntityFlag::kUsesCollision;
    cars[0] = sa::TrafficCarFromVehicle(script, 7, 99000, false);
    Check(sa::CarAI::FindMaximumSpeedForThisCarInTraffic(car, pilot, in) == 15.f,
          "without bUsesCollision the sector list skips it");
    // In the next lane (5.4 m to the left) and parallel it passes: no collision within the second,
    // only the plain car-ahead limit of (1 - 0.2) / 1.3 of cruise.
    script = ScriptCar({-5.4f, 12.f, 0.f}, {0.f, -1.f, 0.f}, {0.f, -0.3f, 0.f});
    cars[0] = sa::TrafficCarFromVehicle(script, 7, 99000, false);
    const float passing = sa::CarAI::FindMaximumSpeedForThisCarInTraffic(car, pilot, in);
    Check(passing > seen, "one in its own oncoming lane slows the car less than one in its lane");

    // Nose to nose after 15 s standing: the car at the lower id avoids; a car on rails goes under
    // real physics first (0x42D4C1).
    sa::CarAIState stood = car;
    stood.moveSpeed = {};
    sa::AutoPilot rails;
    rails.onRails = true;
    rails.timeSwitchedToRealPhysics = 1000;
    rails.timeToStartMission = 1000;
    sa::TrafficCar facing = sa::TrafficCarFromVehicle(ScriptCar({0.2f, 7.f, 0.f}, {0.f, -1.f, 0.f}, {}), 7, 1000, false);
    float limit = 15.f;
    sa::CarAI::SlowCarDownForOtherCar(facing, stood, rails, limit, 15.f, 30000);
    Check(!rails.onRails && rails.drivingStyle == sa::DrivingStyle::AvoidCars && rails.tempActionTime == 31000 &&
              rails.timeSwitchedToRealPhysics == 30000 && rails.timeToStartMission == 32000 && limit == 3.f,
          "nose to nose 15 s: off the rails, avoiding for 1 s at a fifth of cruise");
    sa::AutoPilot other;
    other.onRails = true;
    other.timeSwitchedToRealPhysics = 1000;
    facing.isVehicle = false;
    limit = 15.f;
    sa::CarAI::SlowCarDownForOtherCar(facing, stood, other, limit, 15.f, 30000);
    Check(other.onRails && other.drivingStyle == sa::DrivingStyle::StopForCars, "the rule needs a vehicle");
    facing.isVehicle = true;
    facing.timeSwitchedToRealPhysics = 20000;
    sa::CarAI::SlowCarDownForOtherCar(facing, stood, other, limit, 15.f, 30000);
    Check(other.onRails && other.drivingStyle == sa::DrivingStyle::StopForCars,
          "a script car that moved 10 s ago does not start it");

    std::uint32_t moved = 5;
    sa::NoteVehicleProgress({0.04f, 0.03f, 0.f}, moved, 900);
    Check(moved == 5, "0.05 a frame is not progress");
    sa::NoteVehicleProgress({0.04f, 0.031f, 5.f}, moved, 900);
    Check(moved == 900, "faster in the plane is");
}

// A kinematic car: speed from the pedals, yaw from the steering angle (2.7 m wheelbase),
// m per 1/50 s as CPhysical's move speed.
struct Kinematic {
    sa::CarAIState state;
    float speed{}, heading{};
    void Step(const sa::CarAIControls& controls, float dt) {
        speed += (controls.gasPedal * 6.0f - controls.brakePedal * 10.0f) * dt;
        if (speed < 0.f) speed = 0.f;
        heading += speed * std::tan(controls.steerAngle) / 2.7f * dt;
        state.forward = {std::cos(heading), std::sin(heading), 0.f};
        state.position.x += state.forward.x * speed * dt;
        state.position.y += state.forward.y * speed * dt;
        state.moveSpeed = {state.forward.x * speed / 50.f, state.forward.y * speed / 50.f, 0.f};
    }
};

void SyntheticDrive() {
    sa::PathFind paths;
    if (!paths.LoadPathFindData(36, Road())) {
        Check(false, "synthetic road loads");
        return;
    }
    bool sharp = false;
    Check(sa::CarAI::FindPathDirection(paths, {36, 3}, {36, 4}, {36, 5}, sharp) == 1 && !sharp, "straight on");
    Check(sa::CarAI::FindPathDirection(paths, {36, 3}, {36, 4}, {36, 3}, sharp) != 1 && sharp, "back is a sharp turn");
    Kinematic car;
    car.state.id = 1;
    car.state.model = 400;
    car.state.boxMin = {-1, -2.4f, -0.8f};
    car.state.boxMax = {1, 2.4f, 0.8f};
    car.state.position = {60, 100 - 2.7f, 0};
    car.state.forward = {1, 0, 0};
    sa::AutoPilot pilot;
    pilot.currentNode = {36, 2};
    pilot.nextNode = {36, 3};
    pilot.currentNavi = sa::CarAI::NaviBetween(paths, {36, 1}, {36, 2});
    pilot.nextNavi = sa::CarAI::NaviBetween(paths, {36, 2}, {36, 3});
    pilot.currentDirection = pilot.nextDirection = -1;
    pilot.cruiseSpeed = 15;
    pilot.laneChangeCounter = 5;
    sa::CrtRandom random(3);
    sa::CarAIInputs in;
    float worstSide = 0.f;
    for (int step = 0; step < 30 * 20; ++step) {
        in.timeInMs = 1000 + step * 33;
        const auto controls = sa::CarAI::SteerAICarWithPhysics(paths, car.state, pilot, in, random);
        car.Step(controls, 1.0f / 30.0f);
        if (step > 60 && car.state.position.x < 380.f) {
            worstSide = std::max(worstSide, std::abs(car.state.position.y - (100.f - 2.7f)));
        }
    }
    Check(car.state.position.x > 250.f, "the car drives along the road");
    Check(worstSide < 1.0f, "within a metre of its lane");
    const float cruiseMs = 15.f / 60.f * 50.f;
    Check(std::abs(car.speed - cruiseMs) < 2.f || car.state.position.x > 380.f, "at about its cruise speed");
    std::cout << "synthetic drive: x " << car.state.position.x << ", worst lane error " << worstSide << " m, speed "
              << car.speed << " m/s\n";
    // A stopped car in the lane ahead: this one stops behind it.
    Kinematic follower = Kinematic{};
    follower.state = car.state;
    follower.state.position = {60, 100 - 2.7f, 0};
    follower.state.forward = {1, 0, 0};
    follower.speed = 0.f;
    follower.heading = 0.f;
    sa::AutoPilot second = sa::AutoPilot{};
    second.currentNode = {36, 2};
    second.nextNode = {36, 3};
    second.currentNavi = sa::CarAI::NaviBetween(paths, {36, 1}, {36, 2});
    second.nextNavi = sa::CarAI::NaviBetween(paths, {36, 2}, {36, 3});
    second.currentDirection = second.nextDirection = -1;
    second.cruiseSpeed = 8;
    second.laneChangeCounter = 5;
    std::vector<sa::TrafficCar> traffic(1);
    traffic[0].id = 2;
    traffic[0].position = {150, 100 - 2.7f, 0};
    traffic[0].forward = {1, 0, 0};
    traffic[0].boxMin = car.state.boxMin;
    traffic[0].boxMax = car.state.boxMax;
    in.cars = traffic;
    for (int step = 0; step < 30 * 20; ++step) {
        in.timeInMs = 1000 + step * 33;
        follower.Step(sa::CarAI::SteerAICarWithPhysics(paths, follower.state, second, in, random), 1.0f / 30.0f);
    }
    const float gap = traffic[0].position.x - follower.state.position.x;
    Check(gap > 4.8f && gap < 12.f && follower.speed < 0.5f, "stops a few metres behind a stopped car");
    std::cout << "queue: stopped " << gap << " m behind, speed " << follower.speed << " m/s\n";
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

void RealDrive() {
    const char* content = std::getenv("SA_CONTENT");
    if (!content) {
        std::cout << "SA_CONTENT not set: real road drive skipped\n";
        return;
    }
    sa::PathFind paths;
    if (!LoadNodes(paths, content)) {
        Check(false, "content path nodes load");
        return;
    }
    // Cars made by GenerateOneRandomCar's placement around downtown Los Santos drive for 60 s.
    sa::CarCtrl cars;
    sa::CarCreationWorld world;
    world.isSphereVisible = [](const sa::Vector3&, float) { return false; };
    world.isAreaClear = [](const sa::Vector3&, float) { return true; };
    sa::CrtRandom random(5);
    int drives = 0, moving = 0, onRoad = 0;
    int misses[4]{};
    for (int attempt = 0; attempt < 200 && drives < 8; ++attempt) {
        const auto coors = cars.GenerateCarCreationCoors2(paths, {1480.f, -1740.f, 13.f}, 0.f, 1.f, -1.0001f, true, 160.f,
                                                          38.f, true, true, attempt * 5000u, world, random);
        if (!coors) {
            ++misses[0];
            continue;
        }
        const sa::PathNode* from = paths.GetPathNode(coors->first);
        const sa::PathNode* to = paths.GetPathNode(coors->second);
        if (!from || !to || from->NumLinks() < 2) {
            ++misses[1];
            continue;
        }
        sa::AutoPilot pilot;
        pilot.currentNode = coors->first;
        pilot.nextNode = coors->second;
        pilot.nextNavi = sa::CarAI::NaviBetween(paths, coors->first, coors->second);
        const auto below = [](sa::PathNodeAddress a, sa::PathNodeAddress b) {
            return a.area != b.area ? a.area < b.area : a.node < b.node;
        };
        pilot.nextDirection = below(coors->first, coors->second) ? -1 : 1;
        for (unsigned i = 0; i < from->NumLinks(); ++i) {
            const auto other = paths.Areas()[from->address.area].links[static_cast<std::size_t>(from->baseLink) + i];
            const auto navi = paths.Areas()[from->address.area].navigationLinks[static_cast<std::size_t>(from->baseLink) + i];
            if (navi != pilot.nextNavi && sa::CarAI::Navigation(paths, navi)) {
                pilot.currentNavi = navi;
                pilot.currentDirection = below(other, coors->first) ? -1 : 1;
                break;
            }
        }
        const sa::PathNavigationNode* link = sa::CarAI::Navigation(paths, pilot.nextNavi);
        if (!link || pilot.currentNavi == sa::kNoNavi) {
            ++misses[2];
            continue;
        }
        const int lanes = link->attachedTo == coors->second ? (link->lanes & 7) : ((link->lanes >> 3) & 7);
        if (lanes == 0) {
            ++misses[3];
            continue;
        }
        ++drives;
        pilot.cruiseSpeed = 15;
        pilot.laneChangeCounter = 5;
        Kinematic car;
        car.state.id = drives;
        car.state.model = 400;
        car.state.boxMin = {-1, -2.4f, -0.8f};
        car.state.boxMax = {1, 2.4f, 0.8f};
        const sa::Vector3 a = from->Position(), b = to->Position();
        car.heading = std::atan2(b.y - a.y, b.x - a.x);
        car.state.forward = {std::cos(car.heading), std::sin(car.heading), 0.f};
        const sa::Vector3 lane = sa::CarAI::LanePoint(*link, pilot.nextDirection, 0, false);
        car.state.position = {coors->point.x + (lane.x - static_cast<float>(link->position[0]) * 0.125f),
                              coors->point.y + (lane.y - static_cast<float>(link->position[1]) * 0.125f), coors->point.z};
        const sa::Vector3 start = car.state.position;
        sa::CarAIInputs in;
        float worst = 0.f;
        for (int step = 0; step < 30 * 60; ++step) {
            in.timeInMs = 100000 + step * 33;
            car.Step(sa::CarAI::SteerAICarWithPhysics(paths, car.state, pilot, in, random), 1.0f / 30.0f);
            // How far from the route the AI steers along: the lane points of the links.
            const auto point = [&](sa::NaviAddress address, std::int8_t sign, std::int8_t lane, sa::Vector3& out) {
                const sa::PathNavigationNode* navi = sa::CarAI::Navigation(paths, address);
                if (navi) {
                    out = sa::CarAI::LanePoint(*navi, sign, lane, false);
                }
                return navi != nullptr;
            };
            sa::Vector3 p{}, c{}, n{};
            const bool hasPrevious = point(pilot.previousNavi, pilot.previousDirection, pilot.currentLane, p);
            if (point(pilot.currentNavi, pilot.currentDirection, pilot.currentLane, c) &&
                point(pilot.nextNavi, pilot.nextDirection, pilot.nextLane, n)) {
                const auto distanceTo = [&](const sa::Vector3& a, const sa::Vector3& b) {
                    const float sx = b.x - a.x, sy = b.y - a.y, len2 = sx * sx + sy * sy;
                    const float t = len2 > 0.f ? std::clamp(((car.state.position.x - a.x) * sx + (car.state.position.y - a.y) * sy) / len2, 0.f, 1.f) : 0.f;
                    const float ex = a.x + sx * t - car.state.position.x, ey = a.y + sy * t - car.state.position.y;
                    return std::sqrt(ex * ex + ey * ey);
                };
                if (step > 30) {
                    worst = std::max(worst, std::min(hasPrevious ? distanceTo(p, c) : 1e9f, distanceTo(c, n)));
                }
            }
        }
        const float travelled = std::hypot(car.state.position.x - start.x, car.state.position.y - start.y);
        moving += travelled > 100.f ? 1 : 0;
        onRoad += worst < 6.f ? 1 : 0;
        std::cout << "downtown Los Santos car " << drives << ": " << travelled << " m from the start, at most " << worst
                  << " m off the link\n";
    }
    std::cout << "downtown Los Santos misses: " << misses[0] << " no point, " << misses[1] << " end node, " << misses[2]
              << " no link, " << misses[3] << " no lanes" << std::endl;
    Check(drives > 0, "downtown Los Santos has creation points");
    Check(moving * 2 >= drives, "most cars drive on");
    Check(onRoad == drives, "every car stays near its route");
}

}

// Peds dropped on the pavements of Grove Street walk for 90 s at 1.3 m/s.
void RealWalk() {
    const char* content = std::getenv("SA_CONTENT");
    if (!content) {
        return;
    }
    sa::PathFind paths;
    if (!LoadNodes(paths, content)) {
        return;
    }
    Check(sa::LightForPeds(0) == 2 && sa::LightForPeds(2 * 13000) == 0 && sa::LightForPeds(2 * 16000) == 1,
          "pedestrian lights: red, green, amber");
    int walkers = 0, far = 0, onPath = 0;
    for (int i = 0; i < 6; ++i) {
        sa::PedWander wander;
        wander.direction = static_cast<std::uint8_t>(i);
        wander.randomSeed = static_cast<std::uint16_t>(1234 + i * 777);
        sa::Vector3 position{2495.f + 6.f * i, -1680.f + 3.f * i, 13.5f};
        const sa::Vector3 start = position;
        float worst = 0.f;
        for (int step = 0; step < 30 * 90; ++step) {
            const std::uint32_t time = 100000 + step * 33;
            if (wander.Step(paths, position, static_cast<std::uint32_t>(step), time)) {
                const float dx = wander.target.x - position.x, dy = wander.target.y - position.y;
                const float length = std::sqrt(dx * dx + dy * dy);
                if (length > 0.f) {
                    const float move = std::min(1.3f / 30.f, length);
                    position.x += dx / length * move;
                    position.y += dy / length * move;
                }
            }
            const sa::PathNode* a = paths.GetPathNode(wander.lastNode);
            const sa::PathNode* b = paths.GetPathNode(wander.nextNode);
            if (a && b && step > 30 * 10) {
                const sa::Vector3 p = a->Position(), q = b->Position();
                const float sx = q.x - p.x, sy = q.y - p.y, len2 = sx * sx + sy * sy;
                const float t = len2 > 0.f ? std::clamp(((position.x - p.x) * sx + (position.y - p.y) * sy) / len2, 0.f, 1.f) : 0.f;
                worst = std::max(worst, std::hypot(p.x + sx * t - position.x, p.y + sy * t - position.y));
            }
        }
        ++walkers;
        const float walked = std::hypot(position.x - start.x, position.y - start.y);
        far += walked > 15.f ? 1 : 0;
        onPath += worst < 8.f ? 1 : 0;
        std::cout << "Grove Street ped " << i << ": " << walked << " m from the start, at most " << worst
                  << " m off its path" << std::endl;
    }
    Check(far * 2 >= walkers, "most peds walk away from where they started");
    Check(onPath == walkers, "peds keep to the ped paths");
}

int main() {
    Basics();
    ScriptCarsInTraffic();
    SyntheticDrive();
    RealDrive();
    RealWalk();
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "traffic AI behaviour ok\n";
    return 0;
}
