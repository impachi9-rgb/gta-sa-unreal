// sa::GeneratePedCreationCoors against CPathFind::GeneratePedCreationCoors (0x44E790) of
// gta_sa.exe 1.0 US, run in Unicorn by tools/prepare_ped_creation_coors_oracle.py over the same
// nodes files (bug 290). The visibility and ground answers are the oracle's functions of the
// point bits; the result, the point, the nodes, the fraction, the number of host calls and the
// rand() state afterwards are compared bit for bit.
#include "PathFind.h"
#include "Population.h"
#include "Weather.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::uint32_t Bits(float value) {
    std::uint32_t out;
    std::memcpy(&out, &value, 4);
    return out;
}

float Float(std::uint32_t value) {
    float out;
    std::memcpy(&out, &value, 4);
    return out;
}

std::uint32_t PointHash(const sa::Vector3& p) {
    return Bits(p.x) ^ (Bits(p.y) * 0x9E3779B1u) ^ (Bits(p.z) * 0x85EBCA77u);
}

}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: ped_creation_coors_comparison <fixture> <nodes dir>\n");
        return 2;
    }
    sa::PathFind paths;
    for (std::uint16_t area = 0; area < 64; ++area) {
        std::ifstream in(std::filesystem::path(argv[2]) / ("nodes" + std::to_string(area) + ".dat"), std::ios::binary);
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
        std::string error;
        if (!paths.LoadPathFindData(area, bytes, &error)) {
            std::fprintf(stderr, "nodes%u: %s\n", area, error.c_str());
            return 1;
        }
    }
    std::ifstream fixture(argv[1]);
    std::string line;
    int cases = 0, failures = 0, successes = 0;
    while (std::getline(fixture, line)) {
        std::istringstream row(line);
        std::uint32_t x, y, d[4], allow, visibleMode, groundMode, delta, seed, result, point[3], first, second,
            fraction, visibleCalls, groundCalls, seedAfter;
        row >> x >> y >> d[0] >> d[1] >> d[2] >> d[3] >> allow >> visibleMode >> groundMode >> delta >> seed >> result >>
            point[0] >> point[1] >> point[2] >> first >> second >> fraction >> visibleCalls >> groundCalls >> seedAfter;
        if (!row) {
            std::fprintf(stderr, "bad fixture line %d\n", cases + 1);
            return 1;
        }
        ++cases;
        std::uint32_t portVisibleCalls = 0, portGroundCalls = 0;
        sa::PopulationWorld world;
        world.isSphereVisible = [&](const sa::Vector3& p, float radius) {
            ++portVisibleCalls;
            if (radius != 2.0f) {
                return false;
            }
            return visibleMode == 1 || (visibleMode == 2 && ((PointHash(p) >> 11) & 1));
        };
        world.groundZ = [&](const sa::Vector3& p) -> std::optional<float> {
            ++portGroundCalls;
            const bool found = groundMode == 1 || (groundMode == 2 && ((PointHash(p) >> 13) & 1));
            return found ? std::optional<float>(p.z + Float(delta)) : std::nullopt;
        };
        sa::CrtRandom random(seed);
        const auto coors = sa::GeneratePedCreationCoors(paths, Float(x), Float(y), Float(d[0]), Float(d[1]), Float(d[2]),
                                                        Float(d[3]), allow != 0, world, random);
        bool same = (coors.has_value() == (result != 0)) && random.State() == seedAfter &&
                    portVisibleCalls == visibleCalls && portGroundCalls == groundCalls;
        if (same && coors) {
            ++successes;
            const std::uint32_t portFirst = coors->first.area | (std::uint32_t(coors->first.node) << 16);
            const std::uint32_t portSecond = coors->second.area | (std::uint32_t(coors->second.node) << 16);
            same = Bits(coors->position.x) == point[0] && Bits(coors->position.y) == point[1] &&
                   Bits(coors->position.z) == point[2] && portFirst == first && portSecond == second &&
                   Bits(coors->fraction) == fraction;
        }
        if (!same) {
            if (++failures <= 10) {
                std::fprintf(stderr,
                             "case %d (%.3f, %.3f): exe %u (%u vis, %u ground, seed %u), port %d (%u vis, %u ground, seed %u)\n",
                             cases, Float(x), Float(y), result, visibleCalls, groundCalls, seedAfter, coors ? 1 : 0,
                             portVisibleCalls, portGroundCalls, random.State());
            }
        }
    }
    std::printf("ped creation coors: %d cases, %d found, %d mismatches\n", cases, successes, failures);
    return cases > 0 && failures == 0 ? 0 : 1;
}
