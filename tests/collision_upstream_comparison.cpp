#include "Collision.h"
#include "CollisionWorld.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

// Compares the port with ProcessLineOfSight / ProcessVerticalLine run from gta_sa.exe 1.0 US
// in Unicorn (tools/prepare_collision_oracle.py). Arguments: fixture file, collision folder.
namespace {

float Float(const std::string& hex) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
}

std::uint32_t Bits(float value) {
    return std::bit_cast<std::uint32_t>(value);
}

}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: collision_upstream_comparison <fixture> <collision folder>\n";
        return 2;
    }
    std::ifstream fixture(argv[1]);
    std::map<std::string, std::vector<sa::ColFileEntry>> files;
    sa::ColModel* model = nullptr;
    std::string line;
    int queries = 0, failures = 0, hits = 0, walks = 0;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "model") {
            std::string file, name;
            in >> file >> name;
            auto& entries = files[file];
            if (entries.empty()) {
                std::ifstream col(std::string(argv[2]) + "/" + file, std::ios::binary);
                const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(col)), {});
                std::string error;
                if (!sa::LoadCollisionFile(bytes, entries, &error)) {
                    std::cerr << file << ": " << error << '\n';
                    return 1;
                }
            }
            model = nullptr;
            for (auto& entry : entries) {
                if (entry.name == name) {
                    model = &entry.model;
                    break;
                }
            }
            if (!model) {
                std::cerr << "missing model " << file << ' ' << name << '\n';
                return 1;
            }
            continue;
        }
        if (kind == "sectors") {
            std::string token;
            std::vector<float> values;
            while (in >> token && token != "=") {
                values.push_back(Float(token));
            }
            std::vector<int> expected;
            int index;
            while (in >> index) {
                expected.push_back(index);
            }
            std::vector<int> actual;
            sa::CollisionWorld::ForEachLineSector({values[0], values[1], values[2]}, {values[3], values[4], values[5]},
                [&](std::int32_t x, std::int32_t y) {
                    // CWorld::GetSector clamps both indices to the grid.
                    const auto cx = std::clamp<std::int32_t>(x, 0, 119), cy = std::clamp<std::int32_t>(y, 0, 119);
                    actual.push_back(cy * 120 + cx);
                });
            if (actual != expected) {
                if (failures < 20) {
                    std::cerr << "SECTORS " << line << "\n  port:";
                    for (const int v : actual) std::cerr << ' ' << v;
                    std::cerr << '\n';
                }
                ++failures;
            }
            ++walks;
            continue;
        }
        if (kind != "los" && kind != "vertical") {
            continue; // primitive lines: collision_primitives_comparison
        }
        std::string token;
        std::vector<float> values;
        while (in >> token && token != "=") {
            values.push_back(Float(token));
        }
        int expectedHit;
        in >> expectedHit;
        std::string touchHex;
        in >> touchHex;
        std::uint32_t expected[6];
        for (auto& value : expected) {
            in >> token;
            value = static_cast<std::uint32_t>(std::stoul(token, nullptr, 16));
        }
        int expectedSurface[6];
        for (auto& value : expectedSurface) {
            in >> value;
        }
        sa::Matrix matrix{{values[0], values[1], values[2]}, {values[3], values[4], values[5]},
                          {values[6], values[7], values[8]}, {values[9], values[10], values[11]}};
        const sa::LineSegment segment{{values[12], values[13], values[14]}, {values[15], values[16], values[17]}};
        float touch = values[18];
        sa::ColPoint point;
        const bool hit = kind == "los" ? sa::ProcessLineOfSight(segment, matrix, *model, point, touch)
                                       : sa::ProcessVerticalLine(segment, matrix, *model, point, touch);
        const std::uint32_t actual[6] = {Bits(point.point.x), Bits(point.point.y), Bits(point.point.z),
                                         Bits(point.normal.x), Bits(point.normal.y), Bits(point.normal.z)};
        const int surface[6] = {point.surfaceA, point.pieceA, point.lightingA,
                                point.surfaceB, point.pieceB, point.lightingB};
        bool same = hit == (expectedHit != 0) && Bits(touch) == std::stoul(touchHex, nullptr, 16);
        for (int i = 0; i < 6; ++i) {
            same = same && actual[i] == expected[i] && surface[i] == expectedSurface[i];
        }
        if (!same && failures < 20) {
            std::cerr << "MISMATCH " << line << "\n  port: " << hit << ' ' << std::hex << Bits(touch);
            for (const auto value : actual) std::cerr << ' ' << value;
            std::cerr << std::dec;
            for (const auto value : surface) std::cerr << ' ' << value;
            std::cerr << '\n';
        }
        failures += !same;
        hits += hit;
        ++queries;
    }
    std::cout << queries << " line queries, " << hits << " hits, " << failures << " mismatches\n";
    return failures || queries == 0 ? 1 : 0;
}
