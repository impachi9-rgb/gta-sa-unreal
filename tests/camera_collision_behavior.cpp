#include "CameraCollision.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

// Expectations derived from the gta_sa.exe 1.0 US disassembly of
// CCollision::BuildCacheOfCameraCollision (0x41AC40), CameraConeCastVsWorldCollision
// (0x41B000) and the sphere-cast helpers, on small hand-made worlds.
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

sa::ColSphere Sphere(sa::Vector3 centre, float radius) { return {centre, radius, {0, 0, 0xFF, 0}}; }

// A 10 x 1 x 6 m wall across y = 5 as one box.
sa::ColModel BoxWall() {
    sa::ColModel model;
    model.boxMin = {-5.f, -0.5f, -1.f};
    model.boxMax = {5.f, 0.5f, 5.f};
    model.sphereCentre = {0.f, 0.f, 2.f};
    model.sphereRadius = 6.f;
    model.boxes.push_back({model.boxMin, model.boxMax, {}});
    return model;
}

// The same wall as two triangles in the plane y = 0 (compressed vertices, metres * 128).
sa::ColModel TriangleWall() {
    sa::ColModel model;
    model.boxMin = {-5.f, -0.1f, -1.f};
    model.boxMax = {5.f, 0.1f, 5.f};
    model.sphereCentre = {0.f, 0.f, 2.f};
    model.sphereRadius = 6.f;
    const auto v = [](float x, float z) {
        return sa::ColVertex{static_cast<std::int16_t>(x * 128), 0, static_cast<std::int16_t>(z * 128)};
    };
    model.vertices = {v(-5, -1), v(5, -1), v(5, 5), v(-5, 5)};
    model.triangles = {{0, 1, 2, 0, 0}, {0, 2, 3, 0, 0}};
    return model;
}

sa::CollisionWorld::Building At(std::int32_t model, sa::Vector3 position) {
    sa::CollisionWorld::Building building;
    building.model = model;
    building.matrix.position = position;
    return building;
}

void HelperChecks() {
    const auto box = sa::GetBoundingBoxFromTwoSpheres(Sphere({1, 5, 0}, 0.5f), Sphere({-1, 2, 3}, 9.f));
    Check(box.min.x == -1.5f && box.max.x == 1.5f && box.min.y == 1.5f && box.max.y == 5.5f && box.max.z == 3.5f,
          "bounding box of two spheres uses the first radius");
    Check(sa::GetPrincipleAxis({0.9f, 0.1f, 0.1f}) == 0 && sa::GetPrincipleAxis({0.1f, -0.9f, 0.1f}) == 2 &&
              sa::GetPrincipleAxis({0.5f, 0.5f, 0.5f}) == 4,
          "principal axis 0 / 2 / 4, ties to z");
    const std::array<sa::Vector3, 3> triangle{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}};
    Check(sa::PointInPoly({0.2f, 0.2f, 0}, {0, 0, 1}, triangle), "point inside the triangle");
    Check(!sa::PointInPoly({0.8f, 0.8f, 0}, {0, 0, 1}, triangle), "point outside the triangle");
    // A centre swept past an edge at 0.5 m.
    const float d = sa::ClosestSquaredDistanceBetweenFiniteLines({0.5f, -1, 0.5f}, {0, 0, 0}, {1, 0, 0},
                                                                 {0, 2, 0}, 4.f);
    Check(std::fabs(d - 0.25f) < 1e-6f, "swept distance to an edge");
    Check(sa::SphereCastVsSphere(Sphere({0, -3, 0}, 0.5f), Sphere({0, 3, 0}, 0.5f), Sphere({0, 0, 0}, 0.2f)),
          "a sweep through a sphere hits it");
    Check(!sa::SphereCastVsSphere(Sphere({2, -3, 0}, 0.5f), Sphere({2, 3, 0}, 0.5f), Sphere({0, 0, 0}, 0.2f)),
          "a sweep beside a sphere misses");
    Check(sa::SphereCastVsBBox(Sphere({0, -3, 0}, 0.5f), Sphere({0, 3, 0}, 0.5f), {0.3f, -1, -1}, {1, 1, 1}),
          "the box grows by the radius");
}

void ConeChecks(bool triangles) {
    const std::string kind = triangles ? " (triangles)" : " (box)";
    sa::CollisionWorld world;
    const auto model = world.AddModel(triangles ? TriangleWall() : BoxWall());
    const auto wall = world.AddBuilding(At(model, {0.f, 5.f, 0.f}));
    sa::CameraCollision cast(world);
    const auto lookAt = Sphere({0.f, 0.f, 1.f}, 0.65f);
    const auto camera = Sphere({0.f, 10.f, 1.f}, 0.65f);
    float distance = -1.f;
    Check(cast.CameraConeCastVsWorldCollision(lookAt, camera, distance, 0.03f), "camera behind a wall hits" + kind);
    // The sphere (radius 0.65 d at 10 d) reaches the wall's near face at d = limit. The result
    // is the last bisection point, which may lie on either side within the 0.001 precision.
    const float face = triangles ? 5.f : 4.5f;
    const float limit = face / (10.f + 0.65f);
    Check(std::fabs(distance - limit) < 0.002f, "distance ends at the wall" + kind);
    Check(std::fabs(cast.LastRadiusUsed() - 0.65f * distance) < 1e-6f, "last radius is the radius times d" + kind);
    Check(cast.CacheCount() >= 1 && cast.BuiltCache()[0].entity == wall, "the wall heads the cache" + kind);
    if (triangles) {
        // Near-vertical faces of buildings are also cached from the back.
        bool back = false;
        for (std::int32_t i = 0; i < cast.CacheCount(); ++i) {
            back = back || cast.BuiltCache()[static_cast<std::size_t>(i)].triangle >= 0x7FFF;
        }
        Check(back, "the far side of a vertical building face is cached as a back face" + kind);
        cast.BuildCacheOfCameraCollision(Sphere({0.f, 10.f, 1.f}, 0.65f), Sphere({0.f, 0.f, 1.f}, 0.65f));
        Check(cast.CacheCount() >= 1, "a sweep from behind still caches the building's faces" + kind);
    }

    distance = -1.f;
    Check(!cast.CameraConeCastVsWorldCollision(lookAt, Sphere({0.f, -10.f, 1.f}, 0.65f), distance, 0.03f) &&
              distance == -1.f,
          "camera on the open side misses and leaves the distance" + kind);
    world.ignoreEntity = wall;
    Check(!cast.CameraConeCastVsWorldCollision(lookAt, camera, distance, 0.03f), "pIgnoreEntity is skipped" + kind);
    Check(world.ignoreEntity == wall, "pIgnoreEntity is kept" + kind);
    world.ignoreEntity = -1;
    cast.extraEntitiesToIgnore = {wall};
    Check(!cast.CameraConeCastVsWorldCollision(lookAt, camera, distance, 0.03f), "camera extra entity skipped" + kind);
    cast.extraEntitiesToIgnore.clear();
    cast.collideWithBuildings = false;
    Check(!cast.CameraConeCastVsWorldCollision(lookAt, camera, distance, 0.03f),
          "bCamCollideWithBuildings off" + kind);
}

void ObjectChecks() {
    sa::CollisionWorld world;
    const auto model = world.AddModel(BoxWall());
    // m_nCameraAvoidObject 0: always ignored by the camera; a door never.
    const auto avoided = world.AddObject(At(model, {0.f, 5.f, 0.f}), {false, 0});
    sa::CameraCollision cast(world);
    const auto lookAt = Sphere({0.f, 0.f, 1.f}, 0.65f);
    const auto camera = Sphere({0.f, 10.f, 1.f}, 0.65f);
    float distance = 1.f;
    Check(!cast.CameraConeCastVsWorldCollision(lookAt, camera, distance, 0.03f), "camera-avoid object ignored");
    world.AddObject(At(model, {0.f, 6.f, 0.f}), {true, 0});
    Check(cast.CameraConeCastVsWorldCollision(lookAt, camera, distance, 0.03f), "door object collides");
    // Avoid 3: ignored while gCurCamColVars < 10 (taken from a bound FollowCamera).
    sa::CollisionWorld world3;
    const auto model3 = world3.AddModel(BoxWall());
    world3.AddObject(At(model3, {0.f, 5.f, 0.f}), {false, 3});
    sa::CameraCollision cast3(world3);
    sa::FollowCamera follow;
    cast3.camera = &follow;
    follow.State().colVarsIndex = 5;
    Check(!cast3.CameraConeCastVsWorldCollision(lookAt, camera, distance, 0.03f), "avoid 3 ignored for peds");
    follow.State().colVarsIndex = 12;
    Check(cast3.CameraConeCastVsWorldCollision(lookAt, camera, distance, 0.03f), "avoid 3 collides for vehicles");
    Check(follow.State().lastCollisionRadius == cast3.LastRadiusUsed(), "bound camera gets the last radius");
    (void)avoided;
}

void FollowCameraChecks() {
    // CJ in Grove Street with a wall 1.5 m behind him: the camera comes in front of it.
    sa::CollisionWorld world;
    const auto model = world.AddModel(BoxWall());
    sa::CollisionWorld::Building wall = At(model, {2488.f, -1668.f, 13.f});
    world.AddBuilding(wall);
    sa::CameraCollision cast(world);
    sa::FollowCamera camera;
    cast.camera = &camera;
    sa::PadInput pad;
    sa::FollowCameraInputs in;
    sa::FollowCameraPed ped;
    ped.position = {2488.f, -1666.f, 13.3f};
    ped.forward = {0.f, 1.f, 0.f};
    const auto out = camera.ProcessFrame(pad, ped, in, &cast);
    Check(out.collisionTested, "the follow camera ran the cone cast");
    Check(camera.State().curDistForCam < 1.f, "the wall shortens gCurDistForCam");
    Check(out.source.y > -1667.5f, "the camera stays in front of the wall");

    sa::FollowCamera open;
    const auto free = open.ProcessFrame(pad, ped, in, nullptr);
    Check(free.source.y < -1667.5f && out.source.y > free.source.y + 0.3f, "without the world the camera stands in the wall");
}

void InteriorFollowCameraChecks() {
    // Bug 265: CJ at the CARLS spawn (area 3) facing south with the door wall 1.5 m behind him.
    // Process_FollowPed_SA reads CGame::currArea (0x522DA8): indoors SetColVarsPed takes row
    // 6 + zoom, and the camera stays in front of the wall.
    sa::CollisionWorld world;
    const auto model = world.AddModel(BoxWall());
    world.AddBuilding(At(model, {2496.05f, -1690.93f, 1013.75f}));
    sa::CameraCollision cast(world);
    sa::FollowCamera camera;
    cast.camera = &camera;
    sa::PadInput pad;
    sa::FollowCameraInputs in;
    in.interior = true;
    sa::FollowCameraPed ped;
    ped.position = {2496.05f, -1692.93f, 1014.75f};
    ped.forward = {0.f, -1.f, 0.f};
    for (int step = 0; step < 60; ++step) {
        const auto out = camera.ProcessFrame(pad, ped, in, &cast);
        Check(out.source.y < -1691.43f, "indoors the camera stays in front of the door wall");
    }
    Check(camera.State().colVarsIndex == camera.State().pedZoom + 6u, "indoors the collision row is 6 + zoom");

    sa::FollowCamera outdoors;
    in.interior = false;
    outdoors.ProcessFrame(pad, ped, in, nullptr);
    Check(outdoors.State().colVarsIndex == outdoors.State().pedZoom + 3u, "outdoors the collision row is 3 + zoom");
}

}

int main() {
    HelperChecks();
    ConeChecks(false);
    ConeChecks(true);
    ObjectChecks();
    FollowCameraChecks();
    InteriorFollowCameraChecks();
    if (failures) {
        std::cerr << failures << " checks failed\n";
        return 1;
    }
    std::cout << "camera collision behaviour: all checks passed\n";
    return 0;
}
