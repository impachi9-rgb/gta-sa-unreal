#include "EntitySeekPositions.h"
#include <array>
#include <bit>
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
    std::uint32_t Read() {
        std::uint32_t value{};
        if (!(input >> value)) throw std::runtime_error("incomplete fixture");
        return value;
    }
    float Float() { return std::bit_cast<float>(Read()); }
    sa::Vector3 Vector() { return {Float(), Float(), Float()}; }
    void Check(std::uint32_t value) {
        const auto expected = Read();
        if (value != expected) throw std::runtime_error("expected " + std::to_string(expected)
            + ", got " + std::to_string(value));
    }
    void CheckVector(sa::Vector3 value) {
        Check(std::bit_cast<std::uint32_t>(value.x));
        Check(std::bit_cast<std::uint32_t>(value.y));
        Check(std::bit_cast<std::uint32_t>(value.z));
    }
};
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream fixture(argv[1]);
    if (!fixture) return 2;
    std::array<unsigned, 4> coverage{};
    std::size_t cases = 0, serviceCalls = 0;
    std::string line;
    try {
        while (std::getline(fixture, line)) {
            Row row(line);
            const auto mode = row.Read();
            ++coverage.at(mode);
            const bool matrix = row.Read() != 0;
            const auto simple = row.Vector(), matrixPosition = row.Vector(), forward = row.Vector();
            const float heading = row.Float();
            const auto parameter = row.Vector();
            const float radius = row.Float(), angle = row.Float();
            const auto returned = row.Vector();
            sa::EntitySeekPose target{matrix ? matrixPosition : simple,
                matrix ? std::optional<sa::Vector3>(forward) : std::nullopt, heading};
            std::vector<sa::Vector3> calls;
            const sa::AdjustEntitySeekPosition adjust = [&](sa::Vector3 candidate) {
                calls.push_back(candidate);
                return returned;
            };
            sa::Vector3 result{};
            switch (mode) {
            case 0: result = sa::FixedEntitySeekPosition(parameter, adjust); break;
            case 1: result = sa::StandardEntitySeekPosition(target); break;
            case 2: result = sa::OffsetEntitySeekPosition(target, parameter, adjust); break;
            case 3: result = sa::RadiusEntitySeekPosition(target, radius, angle, adjust); break;
            default: return 2;
            }
            row.Check(static_cast<std::uint32_t>(calls.size()));
            for (auto call : calls) row.CheckVector(call);
            row.CheckVector(result);
            serviceCalls += calls.size();
            std::uint32_t extra;
            if (row.input >> extra) return 2;
            ++cases;
        }
    } catch (const std::exception& error) {
        std::cerr << "entity seek positions mismatch case " << cases << ": " << error.what() << '\n';
        return 1;
    }
    if (cases != 16384 || serviceCalls != 12288 || coverage != std::array<unsigned, 4>{4096, 4096, 4096, 4096}) return 2;
    std::cout << "entity seek positions comparison: 4 functions, 16384 cases, 12288 world-service calls, 0 mismatches\n";
}
