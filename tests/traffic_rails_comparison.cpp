#include "CarRails.h"
#include "ColModel.h"

#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// sa::CarRails::UpdateCarOnRails against gta_sa.exe 1.0 US run in Unicorn on the real car nodes
// and the collision of the map (tools/prepare_traffic_rails_oracle.py): the car's matrix and move
// speed bit for bit, its CAutoPilot, the road heights under its two ends and the stored
// triangles after every call. Arguments: fixture file, converted content folder.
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

std::string Hex(float v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(v));
    return text;
}

std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

struct State {
    sa::RailsCar car;
    sa::AutoPilot pilot;
};

void ReadPoly(std::istream& in, sa::StoredCollPoly& poly) {
    for (sa::Vector3& v : poly.vertices) {
        v = V(in);
    }
    int valid = 0, light = 0;
    in >> valid >> light;
    poly.valid = valid != 0;
    poly.light = static_cast<std::uint8_t>(light);
}

// The order of RailsOracle.state.
void ReadState(std::istream& in, State& s) {
    sa::AutoPilot& p = s.pilot;
    s.car.matrix.right = V(in);
    s.car.matrix.forward = V(in);
    s.car.matrix.up = V(in);
    s.car.matrix.position = V(in);
    s.car.moveSpeed = V(in);
    int dirs[5], style, mission, action, cruise, flags, lane, counter, status;
    in >> p.currentNode.area >> p.currentNode.node >> p.nextNode.area >> p.nextNode.node >> p.previousNode.area >>
        p.previousNode.node >> p.currentNavi >> p.nextNavi >> p.previousNavi;
    for (int& d : dirs) {
        in >> d;
    }
    in >> style >> mission >> action >> p.tempActionTime >> p.timeToStartMission >> p.timeSwitchedToRealPhysics >>
        cruise >> flags >> lane;
    p.speedMultiplier = F(in);
    in >> p.timeEnteredCurve >> p.timeToSpendOnCurve;
    p.speed = F(in);
    p.maxTrafficSpeed = F(in);
    in >> counter >> status;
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
    p.dragCounter = static_cast<std::uint8_t>(counter);
    p.onRails = status == 2;
    s.car.frontHeight = F(in);
    s.car.rearHeight = F(in);
    s.car.steerAngle = F(in);
    ReadPoly(in, s.car.frontPoly);
    ReadPoly(in, s.car.rearPoly);
    in >> s.car.entityWeAreOn;
    for (auto& light : s.car.collisionLighting) {
        int value = 0;
        in >> value;
        light = static_cast<std::uint8_t>(value);
    }
}

// The fields in groups, so that a difference names what is off.
std::vector<std::pair<const char*, std::string>> Groups(const State& s) {
    const sa::AutoPilot& p = s.pilot;
    const auto v3 = [](const sa::Vector3& v) { return Hex(v.x) + ' ' + Hex(v.y) + ' ' + Hex(v.z); };
    std::ostringstream nodes, pilot, curve, poly;
    nodes << p.currentNode.area << ' ' << p.currentNode.node << ' ' << p.nextNode.area << ' ' << p.nextNode.node << ' '
          << p.previousNode.area << ' ' << p.previousNode.node << ' ' << p.currentNavi << ' ' << p.nextNavi << ' '
          << p.previousNavi << ' ' << int{p.previousDirection} << ' ' << int{p.currentDirection} << ' '
          << int{p.nextDirection} << ' ' << int{p.currentLane} << ' ' << int{p.nextLane};
    pilot << static_cast<int>(p.drivingStyle) << ' ' << int{p.mission} << ' ' << int{p.tempAction} << ' '
          << p.tempActionTime << ' ' << p.timeToStartMission << ' ' << p.timeSwitchedToRealPhysics << ' '
          << int{p.cruiseSpeed} << ' ' << ((p.stayInFastLane ? 8 : 0) | (p.stayInSlowLane ? 16 : 0)) << ' '
          << int{p.laneChangeCounter} << ' ' << Hex(p.speedMultiplier) << ' ' << (p.onRails ? 2 : 3);
    curve << p.timeEnteredCurve << ' ' << p.timeToSpendOnCurve << ' ' << Hex(p.speed) << ' ' << Hex(p.maxTrafficSpeed);
    for (const sa::StoredCollPoly* stored : {&s.car.frontPoly, &s.car.rearPoly}) {
        poly << int{stored->valid};
        if (stored->valid) {
            for (const sa::Vector3& v : stored->vertices) {
                poly << ' ' << v3(v);
            }
            poly << ' ' << int{stored->light};
        }
        poly << " | ";
    }
    std::ostringstream lighting;
    for (const auto light : s.car.collisionLighting) {
        lighting << int{light} << ' ';
    }
    return {{"right", v3(s.car.matrix.right)},
            {"forward", v3(s.car.matrix.forward)},
            {"up", v3(s.car.matrix.up)},
            {"position", v3(s.car.matrix.position)},
            {"move speed", v3(s.car.moveSpeed)},
            {"nodes", nodes.str()},
            {"pilot", pilot.str()},
            {"curve", curve.str()},
            {"heights", Hex(s.car.frontHeight) + ' ' + Hex(s.car.rearHeight) + ' ' + std::to_string(p.dragCounter)},
            {"steer", Hex(s.car.steerAngle)},
            {"stored triangles", poly.str()},
            {"entity", std::to_string(s.car.entityWeAreOn)},
            {"lighting", lighting.str()}};
}

sa::Matrix ReadMatrix(std::istream& in) {
    sa::Matrix m;
    m.right = V(in);
    m.forward = V(in);
    m.up = V(in);
    m.position = V(in);
    return m;
}

}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: traffic_rails_comparison <fixture> <content>\n";
        return 1;
    }
    const std::filesystem::path content = argv[2];
    sa::PathFind paths;
    for (std::uint16_t area = 0; area < 64; ++area) {
        const std::string text = Read(content / "paths" / ("nodes" + std::to_string(area) + ".dat"));
        if (!paths.LoadPathFindData(area, std::vector<std::uint8_t>(text.begin(), text.end()))) {
            std::cerr << "nodes" << area << ".dat does not load\n";
            return 1;
        }
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    std::map<std::string, std::vector<sa::ColFileEntry>> files;
    std::unique_ptr<sa::CollisionWorld> world;
    sa::RailsCar model;
    int calls = 0, failed = 0, routes = 0, stepped = 0, shown = 0;
    std::map<std::string, int> wrong;
    std::string line, error;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind, separator;
        in >> kind;
        if (kind == "scene") {
            world = std::make_unique<sa::CollisionWorld>();
        } else if (kind == "building") {
            std::string file, name;
            int uses = 1;
            in >> file >> name >> uses;
            auto& entries = files[file];
            if (entries.empty()) {
                const std::string text = Read(content / "collision" / file);
                if (!sa::LoadCollisionFile(std::vector<std::uint8_t>(text.begin(), text.end()), entries, &error)) {
                    std::cerr << file << ": " << error << '\n';
                    return 1;
                }
            }
            const sa::ColModel* found = nullptr;
            for (const auto& entry : entries) {
                if (entry.name == name) {
                    found = &entry.model;
                    break;
                }
            }
            if (!found) {
                std::cerr << "missing model " << file << ' ' << name << '\n';
                return 1;
            }
            world->AddBuilding({world->AddModel(*found), ReadMatrix(in), uses != 0});
        } else if (kind == "car") {
            model = {};
            in >> model.model >> model.entitySeed;
            model.boxMin = V(in);
            model.boxMax = V(in);
            model.heightAboveRoad = F(in);
            model.id = 1;
        } else if (kind == "call") {
            sa::CarAIInputs inputs;
            std::uint32_t seed = 0;
            in >> inputs.timeInMs >> inputs.frameCounter;
            inputs.timeStep = F(in);
            in >> seed >> separator;
            State before, expected;
            before.car = model;
            expected.car = model;
            ReadState(in, before);
            in >> separator;
            ReadState(in, expected);
            State actual = before;
            sa::CrtRandom random(seed);
            sa::CarRails::UpdateCarOnRails(paths, *world, actual.car, actual.pilot, inputs, random);
            ++calls;
            const auto port = Groups(actual), exe = Groups(expected), start = Groups(before);
            stepped += start[5].second != exe[5].second;
            // A call whose node step chose another link is counted apart (the parking and road
            // block nodes of PickNextNodeRandomly, docs/notes/traffic-collide.ru.md).
            if (port[5].second != exe[5].second) {
                ++routes;
                continue;
            }
            bool same = true;
            for (std::size_t i = 0; i < port.size(); ++i) {
                if (port[i].second != exe[i].second) {
                    same = false;
                    if (wrong[port[i].first]++ < 3 && shown++ < 24) {
                        std::cerr << "call " << calls - 1 << ' ' << port[i].first << ": port " << port[i].second << "\n      exe "
                                  << exe[i].second << '\n';
                    }
                }
            }
            failed += !same;
        }
    }
    std::cout << calls << " calls, " << stepped << " that changed the nodes, " << routes << " with another node chosen, " << failed
              << " differ";
    for (const auto& [name, count] : wrong) {
        std::cout << "; " << name << ' ' << count;
    }
    std::cout << '\n';
    return failed == 0 && calls > 0 && routes * 200 <= stepped * 3 + 200 ? 0 : 1;
}
