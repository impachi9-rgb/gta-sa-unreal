#include "CarAIMission.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

// CCarCtrl::SteerAICarWithPhysicsFollowPath for the missions that chase the player (2, 4, 43) or a
// target vehicle (15, 17, 52, 54, 61, 65..68) (sa::CarAI with CarAIMission's
// PickNextNodeAccordingStrategy and PickNextNodeToChaseCar) against gta_sa.exe 1.0 US run in
// Unicorn on the real car nodes (tools/prepare_car_chase_oracle.py): the controls bit for bit and
// the CAutoPilot the call leaves. Arguments: fixture file, converted content folder.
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

std::uint32_t B(float v) { return std::bit_cast<std::uint32_t>(v); }

// The order of RouteOracle.pilot.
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
    p.cantGoAgainstTraffic = (flags & 64) != 0;
    p.laneChangeCounter = static_cast<std::uint8_t>(lane);
    p.speedMultiplier = F(in);
    for (sa::PathNodeAddress& node : p.pathFindNodes) {
        in >> node.area >> node.node;
    }
    int count = 0;
    in >> count >> p.timeEnteredCurve >> p.timeToSpendOnCurve;
    p.pathFindNodesCount = static_cast<std::uint16_t>(count);
}

std::string WritePilot(const sa::AutoPilot& p) {
    std::ostringstream out;
    out << p.currentNode.area << ' ' << p.currentNode.node << ' ' << p.nextNode.area << ' ' << p.nextNode.node << ' '
        << p.previousNode.area << ' ' << p.previousNode.node << ' ' << p.currentNavi << ' ' << p.nextNavi << ' '
        << p.previousNavi << ' ' << int{p.previousDirection} << ' ' << int{p.currentDirection} << ' '
        << int{p.nextDirection} << ' ' << int{p.currentLane} << ' ' << int{p.nextLane} << ' '
        << static_cast<int>(p.drivingStyle) << ' ' << int{p.mission} << ' ' << int{p.tempAction} << ' '
        << p.tempActionTime << ' ' << p.timeToStartMission << ' ' << p.timeSwitchedToRealPhysics << ' '
        << int{p.cruiseSpeed} << ' '
        << ((p.stayInFastLane ? 8 : 0) | (p.stayInSlowLane ? 16 : 0) | (p.cantGoAgainstTraffic ? 64 : 0)) << ' '
        << int{p.laneChangeCounter} << " |";
    for (const sa::PathNodeAddress& node : p.pathFindNodes) {
        out << ' ' << node.area << ' ' << node.node;
    }
    out << " | " << static_cast<std::int16_t>(p.pathFindNodesCount) << ' ' << p.timeEnteredCurve << ' ' << p.timeToSpendOnCurve;
    return out.str();
}

// When no link qualifies the exe leaves the node word of the next node as its stack held it.
void MatchUnsetNode(sa::PathNodeAddress& port, const sa::PathNodeAddress& exe) {
    if (port.area == 0xFFFF && exe.area == 0xFFFF) {
        port.node = exe.node;
    }
}

}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: car_chase_comparison <fixture> <content>\n";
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
    int calls = 0, controls = 0, pilots = 0, stepped = 0, ended = 0, shown = 0;
    sa::CarAIState car;
    std::int16_t region = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind, separator;
        in >> kind;
        if (kind == "car") {
            int steps = 0;
            in >> car.model >> steps >> region;
            car.boxMin = V(in);
            car.boxMax = V(in);
            car.id = 1;
            continue;
        }
        if (kind != "call") {
            continue;
        }
        std::uint32_t timeMs = 0, seed = 0;
        int mission = 0;
        in >> timeMs >> seed >> mission;
        car.forward = V(in);
        car.position = V(in);
        car.moveSpeed = V(in);
        const sa::Vector3 target = V(in);
        in >> separator;
        sa::AutoPilot pilot;
        ReadPilot(in, pilot);
        const bool targetMission = mission >= 15 && mission != 43;
        pilot.targetCar = targetMission ? 7 : -1;
        const sa::AutoPilot before = pilot;
        in >> separator;
        const float steer = F(in), gas = F(in), brake = F(in);
        int handbrake = 0;
        in >> handbrake >> separator;
        sa::AutoPilot expected;
        ReadPilot(in, expected);
        expected.targetCar = pilot.targetCar;
        sa::CarMissionInputs mission_inputs;
        mission_inputs.playerPosition = target;
        mission_inputs.weatherRegion = region;
        std::uint8_t unported = 0;
        mission_inputs.unportedMission = &unported;
        mission_inputs.target = [&](std::int32_t handle) -> std::optional<sa::CarMissionTarget> {
            if (handle != 7) {
                return std::nullopt;
            }
            sa::CarMissionTarget t;
            t.matrix.position = target;
            return t;
        };
        sa::CarAIInputs inputs;
        inputs.timeInMs = timeMs;
        inputs.mission = &mission_inputs;
        sa::CrtRandom random(seed);
        const sa::CarAIControls out = sa::CarAI::SteerAICarWithPhysicsFollowPath(paths, car, pilot, inputs, random);
        MatchUnsetNode(pilot.currentNode, expected.currentNode);
        MatchUnsetNode(pilot.nextNode, expected.nextNode);
        MatchUnsetNode(pilot.previousNode, expected.previousNode);
        ++calls;
        stepped += !(before.nextNode == expected.nextNode);
        ended += expected.mission != before.mission;
        const bool sameControls = B(out.steerAngle) == B(steer) && B(out.gasPedal) == B(gas) &&
                                  B(out.brakePedal) == B(brake) && static_cast<int>(out.handbrake) == handbrake;
        const bool samePilot = WritePilot(pilot) == WritePilot(expected) && unported == 0;
        controls += !sameControls;
        pilots += !samePilot;
        if ((!sameControls || !samePilot) && shown++ < 8) {
            std::cerr << "call " << calls - 1 << " (mission " << mission << ", region " << region << "): steer "
                      << out.steerAngle << " / " << steer << ", gas " << out.gasPedal << " / " << gas << ", brake "
                      << out.brakePedal << " / " << brake << ", handbrake " << out.handbrake << " / " << handbrake
                      << "\n  before " << WritePilot(before) << "\n  port   " << WritePilot(pilot) << "\n  exe    "
                      << WritePilot(expected) << '\n';
        }
    }
    std::cout << calls << " calls, " << stepped << " node steps, " << ended << " chases ended, " << controls
              << " with different controls, " << pilots << " with a different autopilot\n";
    return calls > 0 && controls == 0 && pilots == 0 ? 0 : 1;
}
