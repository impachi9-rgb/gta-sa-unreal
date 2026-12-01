#include "CarAIMission.h"

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// How a mission car joins the road system (sa::CarAIMission: JoinCarWithRoadSystem,
// JoinCarWithRoadSystemGotoCoors, GetCarToGoToCoors, GetCarToGoToCoorsAccurate) against
// gta_sa.exe 1.0 US run in Unicorn on the real car nodes (tools/prepare_car_join_oracle.py): the
// return value of the joins and the whole CAutoPilot after the call. Arguments: fixture file,
// converted content folder.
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

// The order of JoinOracle.pilot.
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
    in >> count;
    p.pathFindNodesCount = static_cast<std::uint16_t>(count);
    p.destination = V(in);
}

std::string Hex(float v) {
    std::ostringstream out;
    out << std::hex << std::bit_cast<std::uint32_t>(v);
    return out.str();
}

std::string WritePilot(const sa::AutoPilot& p) {
    std::ostringstream out;
    out << p.currentNode.area << ' ' << p.currentNode.node << ' ' << p.nextNode.area << ' ' << p.nextNode.node << ' '
        << p.previousNode.area << ' ' << p.previousNode.node << ' ' << p.currentNavi << ' ' << p.nextNavi << ' '
        << p.previousNavi << ' ' << int{p.previousDirection} << ' ' << int{p.currentDirection} << ' '
        << int{p.nextDirection} << ' ' << int{p.currentLane} << ' ' << int{p.nextLane} << ' '
        << static_cast<int>(p.drivingStyle) << ' ' << int{p.mission} << ' ' << int{p.tempAction} << ' '
        << p.tempActionTime << ' ' << p.timeToStartMission << ' ' << p.timeSwitchedToRealPhysics << ' '
        << int{p.cruiseSpeed} << " |";
    for (const sa::PathNodeAddress& node : p.pathFindNodes) {
        out << ' ' << node.area << ' ' << node.node;
    }
    out << " | " << static_cast<std::int16_t>(p.pathFindNodesCount) << ' ' << Hex(p.destination.x) << ' '
        << Hex(p.destination.y) << ' ' << Hex(p.destination.z);
    return out.str();
}

}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: car_join_comparison <fixture> <content>\n";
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
    int cases = 0, failed = 0, shown = 0;
    std::map<std::string, int> per, failedPer;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind, routine, separator;
        in >> kind;
        if (kind != "call") {
            continue;
        }
        std::uint32_t timeMs = 0, seed = 0;
        int model = 0, style = 0, cruiseFlag = 0, result = 0;
        in >> routine >> model >> timeMs >> seed >> style >> cruiseFlag >> result;
        sa::CarAIState car;
        car.model = model;
        car.forward = V(in);
        car.position = V(in);
        const sa::Vector3 target = V(in);
        in >> separator;
        sa::AutoPilot pilot;
        ReadPilot(in, pilot);
        in >> separator;
        sa::AutoPilot expected;
        ReadPilot(in, expected);
        sa::CrtRandom random(seed);
        int answer = result;
        const auto drivingStyle = static_cast<sa::DrivingStyle>(style);
        if (routine == "join") {
            sa::CarAIMission::JoinCarWithRoadSystem(paths, car, pilot, random);
        } else if (routine == "joingoto") {
            answer = sa::CarAIMission::JoinCarWithRoadSystemGotoCoors(paths, car, pilot, target, false, random) ? 1 : 0;
        } else if (routine == "goto") {
            sa::CarAIMission::GetCarToGoToCoors(paths, car, pilot, target, drivingStyle, cruiseFlag != 0, timeMs, random);
        } else {
            sa::CarAIMission::GetCarToGoToCoorsAccurate(paths, car, pilot, target, drivingStyle, cruiseFlag != 0, timeMs,
                                                        random);
        }
        ++cases;
        ++per[routine];
        const bool same = WritePilot(pilot) == WritePilot(expected) && answer == result;
        if (!same) {
            ++failedPer[routine];
            if (shown++ < 8) {
                std::cerr << "case " << cases - 1 << " " << routine << " answer " << answer << " / " << result
                          << "\n  port " << WritePilot(pilot) << "\n  exe  " << WritePilot(expected) << '\n';
            }
            ++failed;
        }
    }
    std::cout << cases << " cases (";
    for (const auto& [routine, count] : per) {
        std::cout << ' ' << routine << ':' << count << '/' << failedPer[routine];
    }
    std::cout << " ), " << failed << " different\n";
    return failed == 0 && cases > 0 ? 0 : 1;
}
