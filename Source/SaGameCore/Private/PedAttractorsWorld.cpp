#include "PedAttractorsWorld.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <unordered_set>
#include <utility>

namespace sa {

namespace {

// 0x564A35: floor((c - r) x 0.02 (0x858B38) + 60 (0x858B34)) in x87 single precision, floored
// as a double (FUN_008219F0) and truncated (_ftol).
std::int32_t SectorIndex(float coordinate) {
    const float scaled = coordinate * 0.02f + 60.0f;
    return static_cast<std::int32_t>(std::floor(static_cast<double>(scaled)));
}

std::int32_t Clamp(std::int32_t index) {
    return index < 1 ? 0 : (index > 118 ? 119 : index);
}

}

void FindAttractorEntitiesInRange(const WorldStreaming& world, const Vector3& centre, float radius,
                                  std::int32_t maxCount, std::vector<std::int32_t>& out, std::vector<bool>* isObject) {
    out.clear();
    if (isObject) {
        isObject->clear();
    }
    const std::int32_t x0 = SectorIndex(centre.x - radius), y0 = SectorIndex(centre.y - radius);
    const std::int32_t x1 = SectorIndex(radius + centre.x), y1 = SectorIndex(radius + centre.y);
    const float limit = radius * radius;
    std::unordered_set<std::int32_t> scanned; // CEntity::m_nScanCode
    const auto list = [&](const std::vector<std::int32_t>& entities, bool objects) {
        for (const std::int32_t entity : entities) {
            if (!world.EntityAlive(entity) || !scanned.insert(entity).second) {
                continue;
            }
            const Vector3& p = world.EntityMatrix(entity).position;
            const float dx = centre.x - p.x, dy = centre.y - p.y, dz = centre.z - p.z;
            if (dy * dy + dz * dz + dx * dx < limit && static_cast<std::int32_t>(out.size()) < maxCount) {
                out.push_back(entity);
                if (isObject) {
                    isObject->push_back(objects);
                }
            }
        }
    };
    for (std::int32_t y = y0; y <= y1; ++y) {
        for (std::int32_t x = x0; x <= x1; ++x) {
            list(world.SectorBuildings(Clamp(x), Clamp(y)), false);
            list(world.SectorDummies(Clamp(x), Clamp(y)), true);
        }
    }
}

PopulationSpread MeasurePopulationSpread(std::span<const PopulationPed> peds, const Vector3& centre,
                                         const Vector3& forward, float radius) {
    PopulationSpread out;
    std::vector<Vector3> near;
    std::set<std::pair<std::int32_t, std::int32_t>> cells;
    for (const PopulationPed& ped : peds) {
        const float dx = ped.position.x - centre.x, dy = ped.position.y - centre.y;
        if (dx * dx + dy * dy > radius * radius) {
            continue;
        }
        near.push_back(ped.position);
        ++out.peds;
        if (forward.x * dy - forward.y * dx > 0.0f) {
            ++out.left;
        } else {
            ++out.right;
        }
        if (ped.attractorEntity >= 0) {
            ++out.atAttractors;
        }
        cells.insert({static_cast<std::int32_t>(std::floor(ped.position.x / 5.0f)),
                      static_cast<std::int32_t>(std::floor(ped.position.y / 5.0f))});
    }
    out.cells = static_cast<std::int32_t>(cells.size());
    if (near.size() > 1) {
        double sum = 0.0;
        for (std::size_t i = 0; i < near.size(); ++i) {
            float best = std::numeric_limits<float>::max();
            for (std::size_t j = 0; j < near.size(); ++j) {
                if (i != j) {
                    const float dx = near[i].x - near[j].x, dy = near[i].y - near[j].y;
                    best = std::min(best, std::sqrt(dx * dx + dy * dy));
                }
            }
            sum += best;
        }
        out.meanNearest = static_cast<float>(sum / static_cast<double>(near.size()));
    }
    return out;
}

}
