#include "CollisionTests.h"
#include "CollisionWorld.h"

#include <algorithm>
#include <cmath>

// CWorld queries over the building, dummy and object lists, read from gta_sa.exe 1.0 US.
// The vehicle and ped lists of CRepeatSector are always empty here: no vehicles or peds
// are held, so the ped/biker/tyre branches of ProcessLineOfSightSectorList never run.
namespace sa {
namespace {

constexpr float kWorldMin = -3000.0f;
constexpr float kWorldClampMax = 2999.0f;
const std::vector<std::int32_t> kEmptyList;

std::int32_t Clamp(std::int32_t sector) {
    return std::clamp(sector, 0, CollisionWorld::kSectors - 1);
}

// CWorld::GetRepeatSector: the unclamped indices & 15.
std::size_t RepeatIndex(std::int32_t x, std::int32_t y) {
    return static_cast<std::size_t>((y & 15) * 16 + (x & 15));
}

}

CollisionWorld::EntityKind CollisionWorld::KindAt(std::int32_t index) const {
    const auto i = static_cast<std::size_t>(index);
    return i < kinds_.size() ? kinds_[i] : EntityKind::Building;
}

const std::vector<std::int32_t>& CollisionWorld::SectorDummies(std::int32_t x, std::int32_t y) const {
    return dummySectors_[static_cast<std::size_t>(Clamp(y) * kSectors + Clamp(x))];
}

const std::vector<std::int32_t>& CollisionWorld::RepeatSectorObjects(std::int32_t x, std::int32_t y) const {
    return objectSectors_[RepeatIndex(x, y)];
}

// CEntity::GetBoundRect (0x534120), as AddBuilding computes it.
CollisionWorld::BoundRect CollisionWorld::GetBoundRect(const Building& entity) const {
    const auto& model = models_[static_cast<std::size_t>(entity.model)];
    BoundRect rect{1000000.0f, -1000000.0f, 1000000.0f, -1000000.0f};
    Vector3 lo = model.boxMin, hi = model.boxMax;
    for (int pass = 0; pass < 2; ++pass) {
        for (const auto& corner : {lo, hi}) {
            const Vector3 p = TransformPoint(entity.matrix, corner);
            rect.left = std::min(rect.left, p.x);
            rect.right = std::max(rect.right, p.x);
            rect.bottom = std::min(rect.bottom, p.y);
            rect.top = std::max(rect.top, p.y);
        }
        std::swap(lo.x, hi.x);
    }
    return rect;
}

std::int32_t CollisionWorld::AddEntity(const Building& entity, EntityKind kind, ObjectCamera camera) {
    buildings_.push_back(entity);
    scanCodes_.push_back(0);
    const auto index = static_cast<std::int32_t>(buildings_.size() - 1);
    kinds_.resize(buildings_.size(), EntityKind::Building);
    cameras_.resize(buildings_.size());
    kinds_.back() = kind;
    cameras_.back() = camera;
    BoundRect rect = GetBoundRect(entity);
    if (kind == EntityKind::Object) {
        // CPhysical::Add: no clamp to the map; y outer, x inner, head insert into the
        // repeat sector list, so far-apart sectors share a list.
        for (std::int32_t y = SectorY(rect.bottom); y <= SectorY(rect.top); ++y) {
            for (std::int32_t x = SectorX(rect.left); x <= SectorX(rect.right); ++x) {
                objectSectors_[RepeatIndex(x, y)].push_back(index);
            }
        }
        return index;
    }
    // CEntity::Add (0x5347D0), as in AddBuilding.
    if (rect.left < kWorldMin) rect.left = kWorldMin;
    if (!(rect.right < 3000.0f)) rect.right = kWorldClampMax;
    if (rect.bottom < kWorldMin) rect.bottom = kWorldMin;
    if (rect.top > 3000.0f) rect.top = kWorldClampMax;
    auto& lists = kind == EntityKind::Dummy ? dummySectors_ : sectors_;
    for (std::int32_t y = SectorY(rect.bottom); y <= SectorY(rect.top); ++y) {
        for (std::int32_t x = SectorX(rect.left); x <= SectorX(rect.right); ++x) {
            lists[static_cast<std::size_t>(Clamp(y) * kSectors + Clamp(x))].push_back(index);
        }
    }
    if (kind == EntityKind::Dummy) {
        RecordDummyCells(index, SectorX(rect.left), SectorY(rect.bottom), SectorX(rect.right), SectorY(rect.top));
    }
    return index;
}

void CollisionWorld::RecordDummyCells(std::int32_t index, std::int32_t x0, std::int32_t y0, std::int32_t x1,
                                      std::int32_t y1) {
    if (dummyCells_.size() <= static_cast<std::size_t>(index)) {
        dummyCells_.resize(static_cast<std::size_t>(index) + 1, {0, 0, -1, -1});
    }
    // Every list the loops above touched: an unclamped range that is empty adds nothing.
    if (x0 > x1 || y0 > y1) {
        dummyCells_[static_cast<std::size_t>(index)] = {0, 0, -1, -1};
        return;
    }
    dummyCells_[static_cast<std::size_t>(index)] = {Clamp(x0), Clamp(y0), Clamp(x1), Clamp(y1)};
}

std::int32_t CollisionWorld::AddDummy(const Building& dummy, ObjectCamera camera) {
    return AddEntity(dummy, EntityKind::Dummy, camera);
}

std::int32_t CollisionWorld::AddObject(const Building& object, ObjectCamera camera) {
    return AddEntity(object, EntityKind::Object, camera);
}

void CollisionWorld::ConvertEntity(std::int32_t index, EntityKind kind) {
    RemoveEntity(index);
    kinds_[static_cast<std::size_t>(index)] = kind;
    if (kind == EntityKind::Object) {
        RemoveAndAddObject(index);
        return;
    }
    BoundRect rect = GetBoundRect(buildings_[static_cast<std::size_t>(index)]);
    if (rect.left < kWorldMin) rect.left = kWorldMin;
    if (!(rect.right < 3000.0f)) rect.right = kWorldClampMax;
    if (rect.bottom < kWorldMin) rect.bottom = kWorldMin;
    if (rect.top > 3000.0f) rect.top = kWorldClampMax;
    for (std::int32_t y = SectorY(rect.bottom); y <= SectorY(rect.top); ++y) {
        for (std::int32_t x = SectorX(rect.left); x <= SectorX(rect.right); ++x) {
            dummySectors_[static_cast<std::size_t>(Clamp(y) * kSectors + Clamp(x))].push_back(index);
        }
    }
    RecordDummyCells(index, SectorX(rect.left), SectorY(rect.bottom), SectorX(rect.right), SectorY(rect.top));
}


// CWorld::CameraToIgnoreThisObject (0x563F40): doors never; then by the object's
// m_nCameraAvoidObject: 1 when gCurCamColVars >= 10, 2 never, 3 when it is < 10, else always.
bool CollisionWorld::CameraToIgnore(std::int32_t index) const {
    const auto i = static_cast<std::size_t>(index);
    const ObjectCamera camera = i < cameras_.size() ? cameras_[i] : ObjectCamera{};
    if (camera.door) {
        return false;
    }
    const bool close = cameraCollisionVars < 10;
    switch (camera.avoid) {
    case 1: return !close;
    case 2: return false;
    case 3: return close;
    default: return true;
    }
}

// ProcessLineOfSightSectorList (0x566EE0), the branch for buildings, objects and dummies.
void CollisionWorld::LineOfSightList(const std::vector<std::int32_t>& list, const LineSegment& line, ColPoint& point,
                                     float& nearest, std::int32_t& entity, const Query& query, bool cameraCheck) {
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const std::int32_t index = *it;
        auto& code = scanCodes_[static_cast<std::size_t>(index)];
        if (code == scanCode_ || index == ignoreEntity) {
            continue;
        }
        const auto& building = buildings_[static_cast<std::size_t>(index)];
        // bIncludeDeadPeds and bIncludeBikers only pass peds.
        if (!building.usesCollision) {
            continue;
        }
        if (cameraCheck && CameraToIgnore(index)) {
            continue;
        }
        code = scanCode_;
        ColModel& model = models_[static_cast<std::size_t>(building.model)];
        // fWeaponSpreadRate widens the model by the distance from the line start, then
        // narrows it again with the opposite operations (which need not restore it exactly).
        float bigger = 0.0f;
        if (weaponSpreadRate > 0.0f) {
            const Vector3& p = building.matrix.position;
            const float dx = p.x - line.start.x, dy = p.y - line.start.y, dz = p.z - line.start.z;
            bigger = std::sqrt(dx * dx + dy * dy + dz * dz) * weaponSpreadRate;
            model.boxMin = {model.boxMin.x - bigger, model.boxMin.y - bigger, model.boxMin.z - bigger};
            model.boxMax = {bigger + model.boxMax.x, bigger + model.boxMax.y, bigger + model.boxMax.z};
            model.sphereRadius = bigger + model.sphereRadius;
            for (auto& sphere : model.spheres) {
                sphere.radius = bigger + sphere.radius;
            }
        }
        if (sa::ProcessLineOfSight(line, building.matrix, model, point, nearest, query.seeThroughCheck,
                                   query.shootThroughCheck, &surfaces)) {
            entity = index;
        }
        if (bigger > 0.0f) {
            model.boxMin = {bigger + model.boxMin.x, bigger + model.boxMin.y, bigger + model.boxMin.z};
            model.boxMax = {model.boxMax.x - bigger, model.boxMax.y - bigger, model.boxMax.z - bigger};
            model.sphereRadius = model.sphereRadius - bigger;
            for (auto& sphere : model.spheres) {
                sphere.radius = sphere.radius - bigger;
            }
        }
    }
}

bool CollisionWorld::ProcessLineOfSight(const Vector3& origin, const Vector3& target, ColPoint& point,
                                        std::int32_t& entity, const Query& query) {
    ++scanCode_;
    entity = -1;
    const LineSegment line{origin, target};
    float nearest = 1.0f;
    ForEachLineSector(origin, target, [&](std::int32_t x, std::int32_t y) {
        // ProcessLineOfSightSector: the spread is off for buildings and comes back for
        // the other lists only when it was positive.
        const float spread = weaponSpreadRate;
        weaponSpreadRate = 0.0f;
        if (query.buildings) {
            LineOfSightList(SectorBuildings(x, y), line, point, nearest, entity, query, false);
        }
        if (spread > 0.0f) {
            weaponSpreadRate = spread;
        }
        if (query.objects) {
            LineOfSightList(RepeatSectorObjects(x, y), line, point, nearest, entity, query, query.cameraIgnoreCheck);
        }
        if (query.dummies) {
            LineOfSightList(SectorDummies(x, y), line, point, nearest, entity, query, false);
        }
    });
    return nearest < 1.0f;
}

// GetIsLineOfSightSectorListClear (0x564970).
bool CollisionWorld::ClearList(const std::vector<std::int32_t>& list, const LineSegment& line, bool seeThroughCheck,
                               bool cameraCheck) {
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const std::int32_t index = *it;
        auto& code = scanCodes_[static_cast<std::size_t>(index)];
        const auto& building = buildings_[static_cast<std::size_t>(index)];
        if (code == scanCode_ || !building.usesCollision) {
            continue;
        }
        code = scanCode_;
        if (index == ignoreEntity || (cameraCheck && CameraToIgnore(index))) {
            continue;
        }
        if (TestLineOfSight(line, building.matrix, models_[static_cast<std::size_t>(building.model)],
                            seeThroughCheck, false, &surfaces)) {
            return false;
        }
    }
    return true;
}

bool CollisionWorld::ForEachClearSector(const Vector3& origin, const Vector3& target,
                                        const std::function<bool(std::int32_t, std::int32_t)>& visit) {
    // The walk of ProcessLineOfSight, stopping at the first blocked sector.
    bool clear = true;
    ForEachLineSector(origin, target, [&](std::int32_t x, std::int32_t y) {
        if (clear) {
            clear = visit(x, y);
        }
    });
    return clear;
}

bool CollisionWorld::GetIsLineOfSightClear(const Vector3& origin, const Vector3& target, const Query& query) {
    ++scanCode_;
    const LineSegment line{origin, target};
    return ForEachClearSector(origin, target, [&](std::int32_t x, std::int32_t y) {
        // GetIsLineOfSightSectorClear (0x568AD0).
        return (!query.buildings || ClearList(SectorBuildings(x, y), line, query.seeThroughCheck, false)) &&
               (!query.objects ||
                ClearList(RepeatSectorObjects(x, y), line, query.seeThroughCheck, query.cameraIgnoreCheck)) &&
               (!query.dummies || ClearList(SectorDummies(x, y), line, query.seeThroughCheck, false));
    });
}

// ProcessVerticalLineSectorList (0x5632B0).
void CollisionWorld::VerticalLineList(const std::vector<std::int32_t>& list, const LineSegment& line, ColPoint& point,
                                      float& nearest, std::int32_t& entity, bool seeThroughCheck,
                                      StoredCollPoly* poly) {
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const std::int32_t index = *it;
        auto& code = scanCodes_[static_cast<std::size_t>(index)];
        const auto& building = buildings_[static_cast<std::size_t>(index)];
        if (code == scanCode_ || !building.usesCollision || index == ignoreEntity) {
            continue;
        }
        code = scanCode_;
        if (sa::ProcessVerticalLine(line, building.matrix, models_[static_cast<std::size_t>(building.model)], point,
                                    nearest, seeThroughCheck, poly, &surfaces)) {
            entity = index;
        }
    }
}

bool CollisionWorld::ProcessVerticalLine(const Vector3& origin, float distance, ColPoint& point,
                                         std::int32_t& entity, const Query& query, StoredCollPoly* poly) {
    ++scanCode_;
    const std::int32_t x = SectorX(origin.x), y = SectorY(origin.y);
    const LineSegment line{origin, {origin.x, origin.y, distance}};
    // CCollision::ProcessVerticalLineTriangle (0x4147E0) sets the vertices, m_bIsActual
    // (0x414D29) and the lighting (0x414D2D) of CStoredCollPoly, as sa::ProcessVerticalLine does.
    // ProcessVerticalLineSector (0x564500).
    float nearest = 1.0f;
    if (query.buildings) {
        VerticalLineList(SectorBuildings(x, y), line, point, nearest, entity, query.seeThroughCheck, poly);
    }
    if (query.objects) {
        VerticalLineList(RepeatSectorObjects(x, y), line, point, nearest, entity, query.seeThroughCheck, poly);
    }
    if (query.dummies) {
        VerticalLineList(SectorDummies(x, y), line, point, nearest, entity, query.seeThroughCheck, poly);
    }
    return nearest < 1.0f;
}

// ProcessVerticalLineSectorList_FillGlobeColPoints (0x5636A0). A hit short of the line end
// is stored and the same entity is tested again from 0.1 m past it, so one entity can add
// several points. point is the original's single stack CColPoint, reused by every test.
bool CollisionWorld::GlobeList(const std::vector<std::int32_t>& list, const LineSegment& line, bool seeThroughCheck,
                               ColPoint& point, std::array<ColPoint, 32>& points, std::int32_t& count) {
    // NaN counts as downwards, as fcomp sets C0 for it.
    const float step = line.end.z - line.start.z >= 0.0f ? 1.0f : -1.0f;
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const std::int32_t index = *it;
        auto& code = scanCodes_[static_cast<std::size_t>(index)];
        const auto& building = buildings_[static_cast<std::size_t>(index)];
        LineSegment local = line;
        for (;;) {
            if (code == scanCode_ || !building.usesCollision) {
                break;
            }
            code = scanCode_;
            float touch = 1.0f;
            if (!sa::ProcessVerticalLine(local, building.matrix, models_[static_cast<std::size_t>(building.model)],
                                         point, touch, seeThroughCheck, nullptr, &surfaces) ||
                count >= 32) {
                break;
            }
            const float beyond = local.end.z - point.point.z;
            local.start = point.point;
            const bool keep = step > 0.0f ? beyond > 0.0f : beyond < 0.0f;
            if (keep) {
                code = scanCode_ - 1;
                points[static_cast<std::size_t>(count++)] = point;
            }
            local.start.z = step * 0.1f + local.start.z;
            if (!keep) {
                break;
            }
        }
    }
    return count > 0;
}

bool CollisionWorld::ProcessVerticalLineFillGlobeColPoints(const Vector3& origin, float distance, const Query& query,
                                                           std::array<ColPoint, 32>& points, std::int32_t& count) {
    ++scanCode_;
    const std::int32_t x = SectorX(origin.x), y = SectorY(origin.y);
    count = 0;
    // The original's slot starts with stack contents; the fields no line test writes
    // (lightingA, depth) start at zero here.
    ColPoint point{};
    const LineSegment line{origin, {origin.x, origin.y, distance}};
    // ProcessVerticalLineSector_FillGlobeColPoints (0x564420): every chosen list, even an
    // empty one, reports whether any point is filled so far.
    bool filled = false;
    const auto list = [&](bool enabled, const std::vector<std::int32_t>& entities) {
        if (enabled && GlobeList(entities, line, query.seeThroughCheck, point, points, count)) {
            filled = true;
        }
    };
    list(query.buildings, SectorBuildings(x, y));
    list(query.vehicles, kEmptyList);
    list(query.peds, kEmptyList);
    list(query.objects, RepeatSectorObjects(x, y));
    list(query.dummies, SectorDummies(x, y));
    return filled;
}

float CollisionWorld::FindGroundZForCoord(float x, float y) {
    ColPoint point;
    std::int32_t entity = -1;
    Query query;
    query.dummies = true;
    return ProcessVerticalLine({x, y, 1000.0f}, -1000.0f, point, entity, query, nullptr) ? point.point.z : 20.0f;
}

float CollisionWorld::FindRoofZFor3DCoord(float x, float y, float z, bool* found) {
    ColPoint point;
    std::int32_t entity = -1;
    Query query;
    query.dummies = true;
    if (ProcessVerticalLine({x, y, z}, 1000.0f, point, entity, query, nullptr)) {
        if (found) *found = true;
        return point.point.z;
    }
    // Without found the original prints a debug message instead.
    if (found) *found = false;
    return 20.0f;
}

// TestSphereAgainstSectorList (0x566140): a one-sphere model at the centre against each
// entity whose bounding sphere it reaches, with CCollision::ProcessColModels.
std::int32_t CollisionWorld::SphereList(const std::vector<std::int32_t>& list, const Vector3& centre, float radius,
                                        std::int32_t ignore, bool cameraCheck) {
    ColModel sphereModel;
    sphereModel.boxMin = {-radius, -radius, -radius};
    sphereModel.boxMax = {radius, radius, radius};
    sphereModel.sphereRadius = radius;
    sphereModel.spheres.push_back({{0.0f, 0.0f, 0.0f}, radius, {}});
    Matrix sphereMatrix;
    sphereMatrix.position = centre;
    std::array<ColPoint, 32> contacts{};
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        const std::int32_t index = *it;
        auto& code = scanCodes_[static_cast<std::size_t>(index)];
        if (code == scanCode_) {
            continue;
        }
        code = scanCode_;
        const auto& building = buildings_[static_cast<std::size_t>(index)];
        if (index == ignore || !building.usesCollision || (cameraCheck && CameraToIgnore(index))) {
            continue;
        }
        ColModel& model = models_[static_cast<std::size_t>(building.model)];
        // CEntity::GetBoundCentre (0x534250).
        const Vector3 bound = TransformPoint(building.matrix, model.sphereCentre);
        const float dx = centre.x - bound.x, dy = centre.y - bound.y, dz = centre.z - bound.z;
        const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!(distance < radius + model.sphereRadius)) {
            continue;
        }
        if (ProcessColModels(sphereMatrix, sphereModel, building.matrix, model, contacts, nullptr, nullptr, false) != 0) {
            return index;
        }
    }
    return -1;
}

std::int32_t CollisionWorld::TestSphereAgainstWorld(const Vector3& centre, float radius, std::int32_t ignore,
                                                    const Query& query) {
    const std::int32_t left = SectorX(centre.x - radius), bottom = SectorY(centre.y - radius);
    const std::int32_t right = SectorX(centre.x + radius), top = SectorY(centre.y + radius);
    ++scanCode_;
    for (std::int32_t y = bottom; y <= top; ++y) {
        for (std::int32_t x = left; x <= right; ++x) {
            std::int32_t hit = -1;
            if (query.buildings && (hit = SphereList(SectorBuildings(x, y), centre, radius, ignore, false)) >= 0) {
                return hit;
            }
            if (query.objects &&
                (hit = SphereList(RepeatSectorObjects(x, y), centre, radius, ignore, query.cameraIgnoreCheck)) >= 0) {
                return hit;
            }
            if (query.dummies && (hit = SphereList(SectorDummies(x, y), centre, radius, ignore, false)) >= 0) {
                return hit;
            }
        }
    }
    return -1;
}

}
