// Headless probe: where sa::GeneratePedCreationCoors (CPathFind::GeneratePedCreationCoors
// 0x44E790) puts peds around a point, over the real nodes*.dat of a content directory (read-only).
// Bug 290 (docs/notes/population-spawn.ru.md).
//
// It lists the pedestrian nodes of the player's region within maxDist + 30 m with their density,
// then runs the generator `samples` times with fresh rand seeds and reports how many points fell
// on each link and on each side of the player (left/right of the camera heading). The camera is a
// plain cone (half angle in degrees) round the heading, standing in for CCamera::IsSphereVisible;
// the ground is taken as found at the point's own height.
//
// Usage: ped_spawn_probe <paths dir> <x> <y> <heading deg> <min> <max> <minOff> <maxOff> [samples] [half angle]
#include "PathFind.h"
#include "Population.h"
#include "Weather.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace sa;

int main(int argc, char** argv) {
    if (argc < 9) {
        std::fprintf(stderr, "usage: ped_spawn_probe <paths dir> <x> <y> <heading> <min> <max> <minOff> <maxOff> [samples] [half angle]\n");
        return 2;
    }
    const fs::path dir = argv[1];
    const float x = std::strtof(argv[2], nullptr), y = std::strtof(argv[3], nullptr);
    const float heading = std::strtof(argv[4], nullptr) * 3.14159265f / 180.0f;
    const float minDist = std::strtof(argv[5], nullptr), maxDist = std::strtof(argv[6], nullptr);
    const float minOff = std::strtof(argv[7], nullptr), maxOff = std::strtof(argv[8], nullptr);
    const int samples = argc > 9 ? std::atoi(argv[9]) : 2000;
    const float halfAngle = (argc > 10 ? std::strtof(argv[10], nullptr) : 40.0f) * 3.14159265f / 180.0f;

    PathFind paths;
    for (std::uint16_t area = 0; area < 64; ++area) {
        fs::path file = dir / ("nodes" + std::to_string(area) + ".dat");
        if (!fs::exists(file)) {
            file = dir / ("NODES" + std::to_string(area) + ".DAT");
        }
        std::ifstream in(file, std::ios::binary);
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
        std::string error;
        if (!paths.LoadPathFindData(area, bytes, &error)) {
            std::fprintf(stderr, "area %u: %s\n", area, error.c_str());
            return 1;
        }
    }
    // The game's heading: 0 looks north (+y), positive turns left (anticlockwise).
    const float fx = -std::sin(heading), fy = std::cos(heading);
    const int region = PathFind::FindRegionForCoors({x, y, 0.0f});
    const PathArea& area = paths.Areas()[static_cast<std::size_t>(region)];
    std::printf("region %d: %u vehicle nodes, %u pedestrian nodes\n", region, area.vehicleNodes, area.pedestrianNodes);
    for (std::uint32_t i = 0; i < area.pedestrianNodes; ++i) {
        const PathNode& node = area.nodes[area.vehicleNodes + i];
        const Vector3 at = node.Position();
        const float d = std::hypot(at.x - x, at.y - y);
        if (d < maxDist + 30.0f) {
            const float side = (at.x - x) * fy - (at.y - y) * fx;
            std::printf("  node %u.%u at %.1f %.1f %.1f dist %.1f %s density %u links %u width %u%s\n", node.address.area,
                        node.address.node, at.x, at.y, at.z, d, side > 0 ? "right" : "left", (node.flags >> 16) & 15,
                        node.NumLinks(), node.width, node.SwitchedOff() ? " off" : "");
        }
    }

    PopulationWorld world;
    world.isSphereVisible = [&](const Vector3& p, float) {
        const float dx = p.x - x, dy = p.y - y;
        const float d = std::hypot(dx, dy);
        return d > 0.0f && (dx * fx + dy * fy) / d > std::cos(halfAngle);
    };
    world.groundZ = [](const Vector3& p) -> std::optional<float> { return p.z - 2.0f; };
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> perLink;
    int left = 0, right = 0, none = 0, visible = 0;
    for (int s = 0; s < samples; ++s) {
        CrtRandom random(static_cast<std::uint32_t>(s) * 2654435761u + 12345u);
        const auto coors = GeneratePedCreationCoors(paths, x, y, minDist, maxDist, minOff, maxOff, false, world, random);
        if (!coors) {
            ++none;
            continue;
        }
        const Vector3 p = coors->position;
        const float side = (p.x - x) * fy - (p.y - y) * fx;
        (side > 0 ? right : left)++;
        visible += world.isSphereVisible(p, 2.0f) ? 1 : 0;
        const auto a = (std::uint32_t(coors->first.area) << 16) | coors->first.node;
        const auto b = (std::uint32_t(coors->second.area) << 16) | coors->second.node;
        ++perLink[{a, b}];
    }
    std::printf("%d samples: %d left, %d right, %d none, %d visible\n", samples, left, right, none, visible);
    for (const auto& [link, count] : perLink) {
        std::printf("  link %u.%u -> %u.%u: %d\n", link.first >> 16, link.first & 0xFFFF, link.second >> 16,
                    link.second & 0xFFFF, count);
    }
    return 0;
}
