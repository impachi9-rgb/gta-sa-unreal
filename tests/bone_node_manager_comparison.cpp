#include "BoneNodeManager.h"
#include <array>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Row {
    std::istringstream input;
    explicit Row(const std::string& line) : input(line) {}
    std::int64_t Read() {
        std::int64_t value{};
        if (!(input >> value)) throw std::runtime_error("incomplete fixture");
        return value;
    }
    void Check(std::int64_t actual) {
        const auto expected = Read();
        if (actual != expected) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(actual));
    }
};
std::vector<std::int64_t> Snapshot(const sa::BoneNodeManager& state) {
    std::vector<std::int64_t> result{state.first, state.last, state.available};
    for (const auto& links : state.links) result.insert(result.end(), {links.previous, links.next});
    return result;
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::size_t histories = 0, operations = 0, step = 0;
    std::array<unsigned, 8> coverage{};
    std::string line;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            sa::BoneNodeManager state;
            state.first = static_cast<std::int32_t>(row.Read());
            state.last = static_cast<std::int32_t>(row.Read());
            state.available = static_cast<std::int32_t>(row.Read());
            for (auto& links : state.links) {
                links.previous = static_cast<std::int32_t>(row.Read());
                links.next = static_cast<std::int32_t>(row.Read());
            }
            std::vector<std::int64_t> events;
            const auto event = [&](std::int64_t kind, std::int32_t node) {
                events.insert(events.end(), {kind, node});
                const auto snapshot = Snapshot(state);
                events.insert(events.end(), snapshot.begin(), snapshot.end());
            };
            sa::BoneNodeLifecycle lifecycle;
            lifecycle.construct = [&](std::int32_t node) { event(0, node); };
            lifecycle.destroy = [&](std::int32_t node) { event(1, node); };
            const auto steps = static_cast<std::size_t>(row.Read());
            for (step = 0; step < steps; ++step) {
                const auto operation = static_cast<std::size_t>(row.Read());
                const auto argument = static_cast<std::int32_t>(row.Read());
                ++coverage.at(operation);
                std::int32_t result = -1;
                events.clear();
                switch (operation) {
                case 0: sa::ConstructBoneNodeManager(state, lifecycle); break;
                case 1: sa::DestroyBoneNodeManager(state, lifecycle); break;
                case 2: result = sa::InitializeBoneNodeManager(state); break;
                case 3: sa::ExitBoneNodeManager(state); break;
                case 4: sa::ResetBoneNodeManager(state); break;
                case 5: result = sa::TakeBoneNode(state).value_or(-1); break;
                case 6: sa::ReturnBoneNode(state, argument); break;
                case 7: result = sa::CountAvailableBoneNodes(state); break;
                default: return 2;
                }
                row.Check(result);
                row.Check(sa::CountAvailableBoneNodes(state));
                for (auto value : Snapshot(state)) row.Check(value);
                row.Check(static_cast<std::int64_t>(events.size()));
                for (auto value : events) row.Check(value);
                ++operations;
            }
            std::int64_t extra;
            if (row.input >> extra) return 2;
            ++histories;
        }
    } catch (const std::exception& error) {
        std::cerr << "bone node manager mismatch history " << histories << ", step " << step
                  << ": " << error.what() << '\n';
        return 1;
    }
    if (histories != 32 || operations != 15104) return 2;
    for (auto count : coverage) if (!count) return 2;
    std::cout << "bone node manager comparison: 8 functions, 32 histories, 15104 operations, 0 mismatches\n";
}
