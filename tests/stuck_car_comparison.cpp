#include "StuckCarCheck.h"
#include <bit>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {
using U = std::uint32_t;
U Bits(float x) { return std::bit_cast<U>(x); }
float Float(U x) { return std::bit_cast<float>(x); }
struct World : sa::StuckCarServices {
    std::array<sa::StuckCarVehicle, 16> vehicles{};
    std::array<U, 16> headings{};
    std::vector<U> config = std::vector<U>(17), events;
    U currentNode{};
    U Index(sa::StuckCarVehicle& v) { return static_cast<U>(&v - vehicles.data()); }
    void Vec(const sa::Vector3& v) { events.insert(events.end(), {Bits(v.x), Bits(v.y), Bits(v.z)}); }
    sa::StuckCarVehicle* ResolveVehicle(std::int32_t handle) override {
        return config[5] && handle >= 0 && (handle & 255) == 1 && (handle >> 8) < 16 ?
            &vehicles[handle >> 8] : nullptr;
    }
    bool IsUpsideDown(sa::StuckCarVehicle& v) override {
        events.insert(events.end(), {1, Index(v)}); return config[6] != 0;
    }
    bool IsVehicleVisible(sa::StuckCarVehicle& v) override {
        events.push_back(2); Vec(v.position); events.push_back(Bits(2.5f)); return config[8] != 0;
    }
    bool MirrorActive() const override { return config[7] != 0; }
    bool IsSphereVisible(const sa::Vector3& p, float radius, bool mirror) override {
        events.push_back(3); Vec(p); events.insert(events.end(), {Bits(radius), mirror});
        return (mirror ? config[10] : config[9]) || (!mirror && currentNode < config[15]);
    }
    std::int16_t MissionEntitiesInCube(const sa::Vector3& minimum, const sa::Vector3& maximum) override {
        events.push_back(4); Vec(minimum); Vec(maximum);
        events.insert(events.end(), {2, 0, 1, 1, 1});
        return static_cast<std::int16_t>(config[11]);
    }
    sa::StuckCarPlacement BetweenNodes(U oldNode, U newNode) override {
        events.insert(events.end(), {7, oldNode, newNode}); currentNode = 0;
        return {{100, 200, 300}, Float(config[16]), config[14] != 0};
    }
    U NthClosestNode(const sa::Vector3& p, std::uint8_t index) override {
        events.push_back(8); Vec(p);
        events.insert(events.end(), {0, 0x497423fe, 0, 1, index, 0, 0, 0});
        currentNode = index; return 0x10000 + index;
    }
    sa::StuckCarPlacement NodeCoordinates(U node) override {
        events.insert(events.end(), {9, node});
        return {{100.f + currentNode, 200, 300}, 0, (config[13] & (1u << currentNode)) != 0};
    }
    float NodeHeading(U node) override {
        events.insert(events.end(), {10, node}); return Float(config[16]);
    }
    void SetCoordinates(sa::StuckCarVehicle& v, const sa::Vector3& p) override {
        events.insert(events.end(), {5, Index(v)}); Vec(p); events.insert(events.end(), {1, 1}); v.position = p;
    }
    void SetHeading(sa::StuckCarVehicle& v, float radians) override {
        events.insert(events.end(), {6, Index(v), Bits(radians)}); headings[Index(v)] = Bits(radians);
    }
    void Configure(const std::vector<U>& values) {
        config = values;
        for (auto& v : vehicles) {
            v = {{Float(config[0]), Float(config[1]), Float(config[2])}, config[3] != 0,
                config[4] != 0, 0x20001, 0x30002};
        }
    }
};
std::vector<U> State(const sa::StuckCarCheck& check, World& world, U result) {
    std::vector<U> out{result};
    for (int i = 0; i < 16; ++i) {
        const auto& e = check.At(i);
        out.insert(out.end(), {static_cast<U>(e.handle), Bits(e.lastPosition.x), Bits(e.lastPosition.y),
            Bits(e.lastPosition.z), e.lastChecked, Bits(e.radius), e.checkTime, e.stuck, e.warp,
            e.warpIfStuck, e.warpIfUpsideDown, e.warpIfInWater, static_cast<std::uint8_t>(e.nodesToCheck)});
    }
    for (int i = 0; i < 16; ++i) {
        const auto& p = world.vehicles[i].position;
        out.insert(out.end(), {Bits(p.x), Bits(p.y), Bits(p.z), world.headings[i]});
    }
    out.push_back(static_cast<U>(world.events.size()));
    out.insert(out.end(), world.events.begin(), world.events.end());
    return out;
}
}
int main(int argc, char** argv) {
    if (argc != 2) { return 2; }
    std::ifstream input(argv[1]);
    if (!input) { return 2; }
    sa::StuckCarCheck check;
    World world;
    std::string line;
    int cases = 0, failures = 0;
    while (std::getline(input, line)) {
        const auto split = line.find('|');
        if (split == std::string::npos) { return 2; }
        std::istringstream command(line.substr(0, split)), expected(line.substr(split+1));
        std::string operation; command >> operation >> std::hex; expected >> std::hex;
        std::vector<U> args, wanted;
        U value;
        while (command >> value) { args.push_back(value); }
        while (expected >> value) { wanted.push_back(value); }
        world.events.clear();
        U result = 0;
        if (operation == "world") { world.Configure(args);
        } else if (operation == "reset") { check.Init(); world.headings.fill(0);
        } else if (operation == "add") {
            check.AddCarToCheck(static_cast<std::int32_t>(args[1]), Float(args[2]), args[3], args[4] != 0,
                args[5] != 0, args[6] != 0, args[7] != 0, std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(args[8])), args[0], world);
        } else if (operation == "process") { check.Process(args[0], world);
        } else if (operation == "warp") {
            world.currentNode = 0;
            result = check.AttemptToWarpVehicle(world.vehicles[0], {Float(args[0]), Float(args[1]), Float(args[2])}, Float(args[3]), world);
        } else if (operation == "remove") { check.RemoveCarFromCheck(static_cast<std::int32_t>(args[0]));
        } else if (operation == "clear") { check.ClearStuckFlagForCar(static_cast<std::int32_t>(args[0]));
        } else if (operation == "has") { result = check.HasCarBeenStuckForAWhile(static_cast<std::int32_t>(args[0]));
        } else if (operation == "contains") { result = check.IsCarInStuckCarArray(static_cast<std::int32_t>(args[0]));
        } else { return 2; }
        const auto actual = State(check, world, result);
        if (actual != wanted) {
            if (failures++ < 15) {
                std::cerr << "case " << cases << " " << operation << " size " << actual.size() << "/" << wanted.size();
                for (std::size_t i = 0; i < actual.size() && i < wanted.size(); ++i) {
                    if (actual[i] != wanted[i]) { std::cerr << " field " << i << " core=" << std::hex << actual[i] << " exe=" << wanted[i] << std::dec; break; }
                }
                std::cerr << '\n';
            }
        }
        ++cases;
    }
    if (cases != 2691) { std::cerr << "incomplete fixture: " << cases << '\n'; return 1; }
    std::cout << "stuck cars: " << cases << " state/call-order comparisons, " << failures << " mismatches\n";
    return failures ? 1 : 0;
}
