#include "CollisionTests.h"
#include "CollisionWorld.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

// CWorld line, vertical and sphere queries over hand-made worlds: list selection, the
// camera and ignore checks, multi-point globe fills, weapon spread and repeat sectors.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

// Boxes stacked along z at the model origin, each 2 x 2 in x/y.
sa::ColModel Boxes(std::initializer_list<std::pair<int, int>> spans) {
    sa::ColModel model;
    model.boxMin = {-1, -1, 1e9f};
    model.boxMax = {1, 1, -1e9f};
    for (const auto& [lowInt, highInt] : spans) {
        const float low = static_cast<float>(lowInt), high = static_cast<float>(highInt);
        model.boxes.push_back({{-1, -1, low}, {1, 1, high}, {}});
        model.boxMin.z = std::fmin(model.boxMin.z, low);
        model.boxMax.z = std::fmax(model.boxMax.z, high);
    }
    model.sphereCentre = {0, 0, (model.boxMin.z + model.boxMax.z) / 2};
    model.sphereRadius = 3;
    return model;
}

sa::CollisionWorld::Building At(std::int32_t model, float x, float y, float z = 0) {
    sa::CollisionWorld::Building entity;
    entity.model = model;
    entity.matrix.position = {x, y, z};
    return entity;
}

using Query = sa::CollisionWorld::Query;

Query Lists(bool buildings, bool objects, bool dummies) {
    Query query;
    query.buildings = buildings;
    query.objects = objects;
    query.dummies = dummies;
    return query;
}

}

int main() {
    sa::CollisionWorld world;
    const auto box = world.AddModel(Boxes({{0, 1}}));
    const auto stack = world.AddModel(Boxes({{0, 1}, {3, 4}}));
    const auto building = world.AddBuilding(At(box, 0, 0));
    const auto dummy = world.AddDummy(At(box, 10, 0));
    const auto object = world.AddObject(At(box, 20, 0), {false, 0});
    const auto tower = world.AddDummy(At(stack, 40, 0));
    Check(world.KindAt(building) == sa::CollisionWorld::EntityKind::Building &&
              world.KindAt(dummy) == sa::CollisionWorld::EntityKind::Dummy &&
              world.KindAt(object) == sa::CollisionWorld::EntityKind::Object,
          "entity kinds");
    Check(world.SectorBuildings(60, 60).size() == 1 && world.SectorDummies(60, 60).size() == 2 &&
              world.SectorDummies(60, 60).back() == tower && world.SectorBuildings(59, 59).size() == 1,
          "buildings and dummies share sectors, separate lists");
    // CRepeatSector: indices & 15, so sectors 16 apart share the object list.
    Check(&world.RepeatSectorObjects(60, 60) == &world.RepeatSectorObjects(76, 44) &&
              world.RepeatSectorObjects(60, 60).size() == 1,
          "object lists repeat every 16 sectors");

    sa::ColPoint point;
    std::int32_t entity = -1;
    const sa::Vector3 west{-5, 0, 0.5f}, east{45, 0, 0.5f};
    Check(world.ProcessLineOfSight(west, east, point, entity, Lists(true, false, false)) && entity == building &&
              point.point.x == -1.0f,
          "buildings only: the building face");
    Check(world.ProcessLineOfSight(west, east, point, entity, Lists(false, false, true)) && entity == dummy &&
              point.point.x == 9.0f,
          "dummies only: the nearest dummy");
    Check(world.ProcessLineOfSight(west, east, point, entity, Lists(false, true, false)) && entity == object,
          "objects only");
    Query vehicles = Lists(false, false, false);
    vehicles.vehicles = vehicles.peds = true;
    Check(!world.ProcessLineOfSight(west, east, point, entity, vehicles) && entity == -1,
          "no vehicles or peds are held");

    // CameraToIgnoreThisObject on the object list: avoid 0 is always ignored.
    Query camera = Lists(false, true, false);
    camera.cameraIgnoreCheck = true;
    Check(!world.ProcessLineOfSight(west, east, point, entity, camera), "avoid 0 ignored by the camera");
    Check(world.GetIsLineOfSightClear(west, east, camera), "avoid 0 clear for the camera");
    sa::CollisionWorld cameraWorld;
    const auto cameraBox = cameraWorld.AddModel(Boxes({{0, 1}}));
    const auto avoid1 = cameraWorld.AddObject(At(cameraBox, 0, 0), {false, 1});
    const auto avoid3 = cameraWorld.AddObject(At(cameraBox, 10, 0), {false, 3});
    const auto door = cameraWorld.AddObject(At(cameraBox, 20, 0), {true, 0});
    cameraWorld.cameraCollisionVars = 0;
    Check(cameraWorld.ProcessLineOfSight(west, east, point, entity, camera) && entity == avoid1,
          "avoid 1 kept below 10 camera collision vars");
    cameraWorld.cameraCollisionVars = 12;
    Check(cameraWorld.ProcessLineOfSight(west, east, point, entity, camera) && entity == avoid3,
          "avoid 1 ignored and avoid 3 kept from 10");
    cameraWorld.cameraCollisionVars = 0;
    cameraWorld.ignoreEntity = avoid1;
    Check(cameraWorld.ProcessLineOfSight(west, east, point, entity, camera) && entity == door,
          "doors are never ignored; pIgnoreEntity skips avoid 1");

    // pIgnoreEntity and GetIsLineOfSightClear.
    world.ignoreEntity = building;
    Check(!world.ProcessLineOfSight(west, {5, 0, 0.5f}, point, entity, Lists(true, false, false)),
          "the ignored building is not hit");
    Check(world.GetIsLineOfSightClear(west, {5, 0, 0.5f}, Lists(true, false, false)), "clear past it");
    world.ignoreEntity = -1;
    Check(!world.GetIsLineOfSightClear(west, east, Lists(true, false, false)), "blocked by the building");
    Check(world.GetIsLineOfSightClear({-5, 0, 2}, {45, 0, 2}, Lists(true, true, true)), "clear above the boxes");

    // Vertical lines and the ground and roof helpers.
    sa::StoredCollPoly poly;
    Check(world.ProcessVerticalLine({0, 0, 50}, -50, point, entity, Lists(true, false, false), &poly) &&
              entity == building && point.point.z == 1.0f,
          "vertical line onto the building top");
    Check(!world.ProcessVerticalLine({10, 0, 50}, -50, point, entity, Lists(true, false, false)),
          "the dummy needs the dummies switch");
    Check(world.FindGroundZForCoord(10, 0) == 1.0f, "FindGroundZForCoord sees dummies");
    Check(world.FindGroundZForCoord(500, 500) == 20.0f, "FindGroundZForCoord defaults to 20");
    bool found = true;
    Check(world.FindRoofZFor3DCoord(0, 0, -5, &found) == 0.0f && found, "roof: the box bottom from below");
    Check(world.FindRoofZFor3DCoord(500, 500, 0, &found) == 20.0f && !found, "roof defaults to 20");

    // FillGlobeColPoints: each hit short of the end restarts 0.1 m past it on the same
    // entity. A line starting inside a box hits at its start, so a box is stepped through
    // in 0.1 m points: 4, 3.9 .. 3 for the upper box, then 1 .. 0.1 for the lower one.
    std::array<sa::ColPoint, 32> points{};
    std::int32_t count = 0;
    Check(world.ProcessVerticalLineFillGlobeColPoints({40, 0, 10}, -10, Lists(false, false, true), points, count) &&
              count == 21 && points[0].point.z == 4.0f && std::fabs(points[10].point.z - 3.0f) < 1e-4f &&
              points[11].point.z == 1.0f,
          "both boxes of the tower, top first, in 0.1 m steps");
    Check(world.ProcessVerticalLineFillGlobeColPoints({40, 0, -10}, 10, Lists(false, false, true), points, count) &&
              count == 21 && points[0].point.z == 0.0f && points[10].point.z == 3.0f &&
              std::fabs(points[20].point.z - 4.0f) < 1e-4f,
          "upwards: bottoms first");
    sa::CollisionWorld tall;
    const auto column = tall.AddModel(Boxes({{0, 10}}));
    tall.AddBuilding(At(column, 0, 0));
    Check(tall.ProcessVerticalLineFillGlobeColPoints({0, 0, 20}, -20, Lists(true, false, false), points, count) &&
              count == 32,
          "at most 32 points (gaTempSphereColPoints)");
    Check(!world.ProcessVerticalLineFillGlobeColPoints({40, 0, 10}, -10, Lists(false, false, false), points, count) &&
              count == 0,
          "no lists, no points");

    // TestSphereAgainstWorld: bounding spheres, then CCollision::ProcessColModels.
    Check(world.TestSphereAgainstWorld({0, 0, 0.5f}, 0.5f, -1, Lists(true, false, false)) == building,
          "sphere inside the building box");
    Check(world.TestSphereAgainstWorld({0, 0, 0.5f}, 0.5f, building, Lists(true, false, false)) == -1,
          "the ignored entity");
    Check(world.TestSphereAgainstWorld({0, 0, 1.6f}, 0.5f, -1, Lists(true, true, true)) == -1,
          "a sphere above the box");

    // fWeaponSpreadRate widens the bounding box and spheres (not boxes or triangles) by the
    // distance from the line start; buildings are tested without it; it survives only
    // when positive.
    sa::CollisionWorld spread;
    sa::ColModel ball;
    ball.boxMin = {-1, -1, -1};
    ball.boxMax = {1, 1, 1};
    ball.sphereRadius = 1;
    ball.spheres.push_back({{0, 0, 0}, 1, {}});
    const auto ballModel = spread.AddModel(ball);
    const auto ballBuilding = spread.AddBuilding(At(ballModel, 0, 0));
    const auto ballDummy = spread.AddDummy(At(ballModel, 10, 0));
    spread.weaponSpreadRate = 0.2f;
    Check(spread.ProcessLineOfSight({-5, 0, 2}, {15, 0, 2}, point, entity, Lists(true, false, true)) &&
              entity == ballDummy && spread.weaponSpreadRate == 0.2f,
          "spread widens the dummy, not the building, and is kept");
    Check(std::fabs(spread.Model(ballModel).spheres[0].radius - 1.0f) < 1e-6f &&
              std::fabs(spread.Model(ballModel).boxMax.x - 1.0f) < 1e-6f,
          "the widened model is narrowed again");
    spread.weaponSpreadRate = 0.0f;
    Check(!spread.ProcessLineOfSight({-5, 0, 2}, {15, 0, 2}, point, entity, Lists(true, false, true)),
          "no hit without spread");
    Check(spread.ProcessLineOfSight({-5, 0, 0.5f}, {15, 0, 0.5f}, point, entity, Lists(true, false, true)) &&
              entity == ballBuilding,
          "the nearer building without spread");
    spread.weaponSpreadRate = -1.0f;
    spread.ProcessLineOfSight(west, east, point, entity, Lists(true, false, false));
    Check(spread.weaponSpreadRate == 0.0f, "a spread that is not positive is cleared");

    // The sector walk of GetIsLineOfSightClear stops at the first blocked sector.
    int visited = 0;
    sa::CollisionWorld::ForEachClearSector({0, 0, 0}, {500, 10, 0}, [&](std::int32_t, std::int32_t) {
        return ++visited < 3;
    });
    Check(visited == 3, "the clear walk stops early");

    // CCollision::TestLineSphere.
    Check(sa::TestLineSphere({{-5, 0, 0}, {5, 0, 0}}, {{0, 0, 0}, 1, {}}), "line through a sphere");
    Check(!sa::TestLineSphere({{-5, 2, 0}, {5, 2, 0}}, {{0, 0, 0}, 1, {}}), "line beside a sphere");
    Check(sa::TestLineSphere({{0.5f, 0, 0}, {0.5f, 0, 0}}, {{0, 0, 0}, 1, {}}), "a point inside a sphere");

    {
        // Bug 280: RemoveEntity erases a dummy from the lists it was put into (dummyCells_), not
        // from all 14400. Against the old rule (every occurrence in every dummy list goes), over
        // random dummies and objects across the map and its clamped edges, moved through
        // MutableMatrix and converted back and forth.
        sa::CollisionWorld random;
        const auto small = random.AddModel(Boxes({{0, 1}}));
        sa::ColModel wide = Boxes({{0, 1}});
        wide.boxMin = {-130, -70, 0};
        wide.boxMax = {130, 70, 1};
        const auto large = random.AddModel(wide);
        std::uint32_t seed = 12345;
        const auto next = [&seed] {
            seed = seed * 1664525u + 1013904223u;
            return seed >> 8;
        };
        const auto coordinate = [&] { return static_cast<float>(static_cast<std::int32_t>(next() % 6600) - 3300); };
        using Lists = std::vector<std::vector<std::int32_t>>;
        const auto snapshot = [&random] {
            Lists lists(sa::CollisionWorld::kSectors * sa::CollisionWorld::kSectors);
            for (int y = 0; y < sa::CollisionWorld::kSectors; ++y)
                for (int x = 0; x < sa::CollisionWorld::kSectors; ++x)
                    lists[static_cast<std::size_t>(y * sa::CollisionWorld::kSectors + x)] = random.SectorDummies(x, y);
            return lists;
        };
        const auto without = [](Lists lists, std::int32_t index) {
            for (auto& list : lists) list.erase(std::remove(list.begin(), list.end(), index), list.end());
            return lists;
        };
        std::vector<std::int32_t> entities;
        bool same = true;
        for (int op = 0; op < 3000 && same; ++op) {
            const auto choice = next() % 6;
            if (choice <= 1 || entities.empty()) {
                const auto model = next() % 4 == 0 ? large : small;
                const auto entity = At(model, coordinate(), coordinate());
                entities.push_back(next() % 3 == 0 ? random.AddObject(entity) : random.AddDummy(entity));
                continue;
            }
            const auto index = entities[next() % entities.size()];
            if (choice == 2) {
                random.MutableMatrix(index).position = {coordinate(), coordinate(), 0};
                continue;
            }
            const Lists before = snapshot();
            if (choice == 3) {
                random.RemoveEntity(index);
                same = snapshot() == without(before, index);
            } else {
                const auto kind = choice == 4 ? sa::CollisionWorld::EntityKind::Dummy : sa::CollisionWorld::EntityKind::Object;
                random.ConvertEntity(index, kind);
                same = without(snapshot(), index) == without(before, index);
                if (kind == sa::CollisionWorld::EntityKind::Object) {
                    same = same && snapshot() == without(before, index);
                }
            }
        }
        Check(same, "RemoveEntity of a dummy leaves the dummy lists as walking all of them did");
    }

    if (failures) {
        std::cerr << failures << " collision world checks failed\n";
        return 1;
    }
    std::cout << "collision world behaviour passed\n";
    return 0;
}
