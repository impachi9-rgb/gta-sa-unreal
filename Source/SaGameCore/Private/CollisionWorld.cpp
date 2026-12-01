#include "CollisionWorld.h"

#include <algorithm>
#include <cmath>

namespace sa {
namespace {

constexpr float kSectorSize = 50.0f;    // MAX_WORLD_UNITS / MAX_SECTORS
constexpr float kWorldMin = -3000.0f;
constexpr float kWorldClampMax = 2999.0f;

std::int32_t Clamp(std::int32_t sector) {
    return std::clamp(sector, 0, CollisionWorld::kSectors - 1);
}

}

// GetSectorX/Y as 0x56BA2F computes them: floor(double(x * 0.02f + 60.0f)), where 0.02f
// is the stored float, not 1/50.
std::int32_t CollisionWorld::SectorX(float x) {
    return static_cast<std::int32_t>(std::floor(static_cast<double>(x * 0.02f + 60.0f)));
}

std::int32_t CollisionWorld::SectorY(float y) {
    return SectorX(y);
}

std::int32_t CollisionWorld::AddModel(ColModel model) {
    models_.push_back(std::move(model));
    return static_cast<std::int32_t>(models_.size() - 1);
}

std::int32_t CollisionWorld::AddBuilding(const Building& building) {
    buildings_.push_back(building);
    scanCodes_.push_back(0);
    const auto index = static_cast<std::int32_t>(buildings_.size() - 1);
    const auto& model = models_[static_cast<std::size_t>(building.model)];
    // CEntity::GetBoundRect (0x534120): CRect starts at +-1e6 and StretchToPoint takes four
    // box corners (min, max, then with x swapped) through the entity matrix (0x59C890).
    float left = 1000000.0f, right = -1000000.0f, bottom = 1000000.0f, top = -1000000.0f;
    Vector3 lo = model.boxMin, hi = model.boxMax;
    for (int pass = 0; pass < 2; ++pass) {
        for (const auto& corner : {lo, hi}) {
            const Vector3 p = TransformPoint(building.matrix, corner);
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            bottom = std::min(bottom, p.y);
            top = std::max(top, p.y);
        }
        std::swap(lo.x, hi.x);
    }
    // CEntity::Add (0x5347D0) clamps the rectangle to the map: right at >= 3000 but the
    // top only above 3000, so a top of exactly 3000 stays.
    if (left < kWorldMin) left = kWorldMin;
    if (!(right < 3000.0f)) right = kWorldClampMax;
    if (bottom < kWorldMin) bottom = kWorldMin;
    if (top > 3000.0f) top = kWorldClampMax;
    // It walks the unclamped sector range and clamps each index when it adds the entity,
    // so an edge row or column can receive the entity twice.
    for (std::int32_t y = SectorY(bottom); y <= SectorY(top); ++y) {
        for (std::int32_t x = SectorX(left); x <= SectorX(right); ++x) {
            sectors_[static_cast<std::size_t>(Clamp(y) * kSectors + Clamp(x))].push_back(index);
        }
    }
    return index;
}

const std::vector<std::int32_t>& CollisionWorld::SectorBuildings(std::int32_t x, std::int32_t y) const {
    return sectors_[static_cast<std::size_t>(Clamp(y) * kSectors + Clamp(x))];
}

bool CollisionWorld::ProcessVerticalLine(const Vector3& origin, float distance, ColPoint& point,
                                         std::int32_t& entity, bool seeThroughCheck, StoredCollPoly* poly) {
    const LineSegment line{origin, {origin.x, origin.y, distance}};
    const auto& list = SectorBuildings(SectorX(origin.x), SectorY(origin.y));
    float nearest = 1.0f;
    // ProcessVerticalLineSectorList over the sector's buildings, head first: the lists of
    // FindGroundZFor3DCoord (0x5696C0). The Query overload walks the other lists.
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const auto& building = buildings_[static_cast<std::size_t>(*it)];
        if (!building.usesCollision) {
            continue;
        }
        if (sa::ProcessVerticalLine(line, building.matrix, models_[static_cast<std::size_t>(building.model)], point,
                                    nearest, seeThroughCheck, poly, &surfaces)) {
            entity = *it;
        }
    }
    return nearest < 1.0f;
}

void CollisionWorld::ForEachLineSector(const Vector3& origin, const Vector3& target,
                                       const std::function<void(std::int32_t, std::int32_t)>& visit) {
    const std::int32_t ox = SectorX(origin.x), oy = SectorY(origin.y);
    const std::int32_t tx = SectorX(target.x), ty = SectorY(target.y);
    const auto column = [&](std::int32_t x, std::int32_t from, std::int32_t to) {
        if (from < to) {
            for (std::int32_t y = from; y <= to; ++y) visit(x, y);
        } else {
            for (std::int32_t y = from; y >= to; --y) visit(x, y);
        }
    };
    if (ox == tx && oy == ty) {
        visit(ox, oy);
        return;
    }
    // One column or row: from the origin's sector towards the target's.
    if (ox == tx) {
        column(ox, oy, ty);
        return;
    }
    if (oy == ty) {
        if (ox < tx) {
            for (std::int32_t x = ox; x <= tx; ++x) visit(x, oy);
        } else {
            for (std::int32_t x = ox; x >= tx; --x) visit(x, oy);
        }
        return;
    }
    // The y sector where the line crosses the x edge of column sector x.
    const float slope = (target.y - origin.y) / (target.x - origin.x);
    const auto rowAt = [&](std::int32_t edge) {
        const float edgeX = static_cast<float>(edge - kSectors / 2) * kSectorSize;
        return SectorY((edgeX - origin.x) * slope + origin.y);
    };
    if (origin.x < target.x) {
        std::int32_t end = rowAt(ox + 1);
        column(ox, oy, end);
        for (std::int32_t x = ox + 1; x < tx; ++x) {
            const std::int32_t start = end;
            end = rowAt(x + 1);
            column(x, start, end);
        }
        column(tx, end, ty);
    } else {
        std::int32_t end = rowAt(ox);
        column(ox, oy, end);
        for (std::int32_t x = ox - 1; x > tx; --x) {
            const std::int32_t start = end;
            end = rowAt(x);
            column(x, start, end);
        }
        column(tx, end, ty);
    }
}

bool CollisionWorld::ProcessLineOfSight(const Vector3& origin, const Vector3& target, ColPoint& point,
                                        std::int32_t& entity, bool seeThroughCheck, bool shootThroughCheck) {
    entity = -1;
    ++scanCode_;
    const LineSegment line{origin, target};
    float nearest = 1.0f;
    ForEachLineSector(origin, target, [&](std::int32_t x, std::int32_t y) {
        // ProcessLineOfSightSector / SectorList over the sector's buildings, head first.
        const auto& list = SectorBuildings(x, y);
        for (auto it = list.rbegin(); it != list.rend(); ++it) {
            auto& code = scanCodes_[static_cast<std::size_t>(*it)];
            if (code == scanCode_) {
                continue;
            }
            const auto& building = buildings_[static_cast<std::size_t>(*it)];
            if (!building.usesCollision) {
                continue;
            }
            if (sa::ProcessLineOfSight(line, building.matrix, models_[static_cast<std::size_t>(building.model)], point,
                                       nearest, seeThroughCheck, shootThroughCheck, &surfaces)) {
                entity = *it;
            }
            code = scanCode_;
        }
    });
    return nearest < 1.0f;
}

float CollisionWorld::FindGroundZFor3DCoord(const Vector3& coord, bool* found, std::int32_t* entity) {
    ColPoint point;
    std::int32_t hit = -1;
    // CWorld::FindGroundZFor3DCoord: buildings and dummies, no see-through check.
    if (ProcessVerticalLine(coord, -1000.0f, point, hit, false, nullptr)) {
        if (found) *found = true;
        if (entity) *entity = hit;
        return point.point.z;
    }
    if (found) *found = false;
    if (entity) *entity = -1;
    return 0.0f;
}

}
