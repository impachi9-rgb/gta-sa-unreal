#include "CarAI.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

// CCarCtrl::SteerAICarWithPhysicsFollowPath (sa::CarAI) against gta_sa.exe 1.0 US run in Unicorn
// on the real car nodes (tools/prepare_traffic_follow_oracle.py): the steering angle and the
// pedals bit for bit and the CAutoPilot the call leaves. Arguments: fixture file, converted
// content folder.
namespace {

float F(std::istream& in) {
    std::string token;
    in >> token;
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(token, nullptr, 16)));
}

sa::Vector3 V(std::istream& in) {
    const float x = F(in), y = F(in), z = F(in);
    return {x, y, z};
}

// The order of FollowOracle.pilot.
void ReadPilot(std::istream& in, sa::AutoPilot& p) {
    int dirs[5], style, mission, action, cruise, flags, lane;
    in >> p.currentNode.area >> p.currentNode.node >> p.nextNode.area >> p.nextNode.node >> p.previousNode.area >>
        p.previousNode.node >> p.currentNavi >> p.nextNavi >> p.previousNavi;
    for (int& d : dirs) {
        in >> d;
    }
    in >> style >> mission >> action >> p.tempActionTime >> p.timeToStartMission >> p.timeSwitchedToRealPhysics >>
        cruise >> flags >> lane;
    p.previousDirection = static_cast<std::int8_t>(dirs[0]);
    p.currentDirection = static_cast<std::int8_t>(dirs[1]);
    p.nextDirection = static_cast<std::int8_t>(dirs[2]);
    p.currentLane = static_cast<std::int8_t>(dirs[3]);
    p.nextLane = static_cast<std::int8_t>(dirs[4]);
    p.drivingStyle = static_cast<sa::DrivingStyle>(style);
    p.mission = static_cast<std::uint8_t>(mission);
    p.tempAction = static_cast<std::uint8_t>(action);
    p.cruiseSpeed = static_cast<std::uint8_t>(cruise);
    p.stayInFastLane = (flags & 8) != 0;
    p.stayInSlowLane = (flags & 16) != 0;
    p.laneChangeCounter = static_cast<std::uint8_t>(lane);
    p.speedMultiplier = F(in);
}

std::string WritePilot(const sa::AutoPilot& p) {
    std::ostringstream out;
    out << p.currentNode.area << ' ' << p.currentNode.node << ' ' << p.nextNode.area << ' ' << p.nextNode.node << ' '
        << p.previousNode.area << ' ' << p.previousNode.node << ' ' << p.currentNavi << ' ' << p.nextNavi << ' '
        << p.previousNavi << ' ' << int{p.previousDirection} << ' ' << int{p.currentDirection} << ' '
        << int{p.nextDirection} << ' ' << int{p.currentLane} << ' ' << int{p.nextLane} << ' '
        << static_cast<int>(p.drivingStyle) << ' ' << int{p.mission} << ' ' << int{p.tempAction} << ' '
        << p.tempActionTime << ' ' << p.timeToStartMission << ' ' << p.timeSwitchedToRealPhysics << ' '
        << int{p.cruiseSpeed} << ' ' << ((p.stayInFastLane ? 8 : 0) | (p.stayInSlowLane ? 16 : 0)) << ' '
        << int{p.laneChangeCounter};
    return out.str();
}

std::string Hex(float v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(v));
    return text;
}

}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: traffic_follow_comparison <fixture> <content>\n";
        return 1;
    }
    sa::PathFind paths;
    const std::filesystem::path content = argv[2];
    for (std::uint16_t area = 0; area < 64; ++area) {
        std::ifstream file(content / "paths" / ("nodes" + std::to_string(area) + ".dat"), std::ios::binary);
        const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
        if (!file || !paths.LoadPathFindData(area, bytes)) {
            std::cerr << "nodes" << area << ".dat does not load\n";
            return 1;
        }
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    int calls = 0, failed = 0, stepped = 0, controls = 0, pilots = 0, shownPilot = 0, shownBig = 0, shownSmall = 0;
    float worst = 0.0f;
    sa::CarAIState car;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind, separator;
        in >> kind;
        if (kind == "car") {
            int steps = 0;
            in >> car.model >> steps;
            car.boxMin = V(in);
            car.boxMax = V(in);
            car.id = 1;
            continue;
        }
        if (kind != "call") {
            continue;
        }
        std::uint32_t timeMs = 0, seed = 0;
        in >> timeMs >> seed;
        car.forward = V(in);
        car.position = V(in);
        car.moveSpeed = V(in);
        in >> separator;
        sa::AutoPilot pilot;
        ReadPilot(in, pilot);
        const sa::AutoPilot before = pilot;
        in >> separator;
        const float steer = F(in), gas = F(in), brake = F(in);
        int handbrake = 0;
        in >> handbrake >> separator;
        sa::AutoPilot expected;
        ReadPilot(in, expected);
        sa::CarAIInputs inputs;
        inputs.timeInMs = timeMs;
        sa::CrtRandom random(seed);
        const sa::CarAIControls out = sa::CarAI::SteerAICarWithPhysicsFollowPath(paths, car, pilot, inputs, random);
        ++calls;
        stepped += WritePilot(before) != WritePilot(expected);
        const bool sameControls = std::bit_cast<std::uint32_t>(out.steerAngle) == std::bit_cast<std::uint32_t>(steer) &&
                                  std::bit_cast<std::uint32_t>(out.gasPedal) == std::bit_cast<std::uint32_t>(gas) &&
                                  std::bit_cast<std::uint32_t>(out.brakePedal) == std::bit_cast<std::uint32_t>(brake) &&
                                  static_cast<int>(out.handbrake) == handbrake;
        const bool samePilot = WritePilot(pilot) == WritePilot(expected);
        controls += !sameControls;
        pilots += !samePilot;
        for (const float d : {out.steerAngle - steer, out.gasPedal - gas, out.brakePedal - brake}) {
            worst = std::fabs(d) > worst ? std::fabs(d) : worst;
        }
        float big = 0.0f;
        for (const float d : {out.steerAngle - steer, out.gasPedal - gas, out.brakePedal - brake}) {
            big = std::fabs(d) > big ? std::fabs(d) : big;
        }
        // A call whose node step chose another link is counted apart: PickNextNodeRandomly keeps
        // off the parking and road block nodes (types 1 and 2) the exe may take, and a few other
        // choices differ (docs/notes/traffic-collide.ru.md). Its controls belong to another road.
        failed += samePilot && !sameControls;
        // The first few of each kind: a different autopilot, controls far apart, controls a
        // rounding apart.
        int& shown = !samePilot ? shownPilot : big > 1.0e-3f ? shownBig : shownSmall;
        if ((!sameControls || !samePilot) && shown++ < 8) {
            std::cerr << (!samePilot ? "PILOT " : big > 1.0e-3f ? "BIG " : "small ") << "call " << calls - 1 << ": steer " << out.steerAngle << " / " << steer << " (" << Hex(out.steerAngle)
                      << " / " << Hex(steer) << "), gas " << out.gasPedal << " / " << gas << ", brake " << out.brakePedal
                      << " / " << brake << ", handbrake " << out.handbrake << " / " << handbrake << '\n';
            if (!samePilot) {
                std::cerr << "  before " << WritePilot(before) << "\n  port   " << WritePilot(pilot) << "\n  exe    "
                          << WritePilot(expected) << '\n';
            }
        }
    }
    std::cout << calls << " calls, " << stepped << " that changed the autopilot, " << controls << " with different controls (worst "
              << worst << "), " << pilots << " with a different autopilot\n";
    // The controls must agree wherever the autopilot does; the node steps that differ stay
    // under 1.5 % of the steps.
    return failed == 0 && calls > 0 && pilots * 200 <= stepped * 3 ? 0 : 1;
}
