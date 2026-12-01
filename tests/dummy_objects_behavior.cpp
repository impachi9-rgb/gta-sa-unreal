// Behaviour of CPopulation's dummy objects (DummyObjects): a dummy has no collision, becomes a
// CObject within 80 m of the player (750 m for SAM sites) in the slice of CPopulation::
// ManagePopulation that holds its pool slot, collides with the ped then, and turns back into a
// dummy at its own placement once both are farther than 80 m and no ped touches it.
#include "DummyObjects.h"

#include <cmath>
#include <iostream>
#include <string>

namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

sa::ColVertex Vertex(float x, float y, float z) {
    return {static_cast<std::int16_t>(std::lround(x * 128.0f)), static_cast<std::int16_t>(std::lround(y * 128.0f)),
            static_cast<std::int16_t>(std::lround(z * 128.0f))};
}

sa::ColModel Floor(float half, float z) {
    sa::ColModel m;
    const sa::Vector3 corners[4] = {{-half, -half, z}, {-half, half, z}, {half, half, z}, {half, -half, z}};
    for (const auto& p : corners) {
        m.vertices.push_back(Vertex(p.x, p.y, p.z));
    }
    m.triangles.push_back({0, 1, 2, 0, 0});
    m.triangles.push_back({0, 2, 3, 0, 0});
    m.boxMin = {-half, -half, z - 0.1f};
    m.boxMax = {half, half, z + 0.1f};
    m.sphereCentre = {0, 0, z};
    m.sphereRadius = half * 1.5f;
    return m;
}

// A 1 m box (a crate) standing on the floor.
sa::ColModel Crate() {
    sa::ColModel m;
    m.boxes.push_back({{-0.5f, -0.5f, 0.0f}, {0.5f, 0.5f, 1.0f}, {0, 0, 0xFF, 0}});
    m.boxMin = {-0.5f, -0.5f, 0.0f};
    m.boxMax = {0.5f, 0.5f, 1.0f};
    m.sphereCentre = {0.0f, 0.0f, 0.5f};
    m.sphereRadius = 0.9f;
    return m;
}

sa::Matrix At(float x, float y, float z) {
    sa::Matrix m;
    m.position = {x, y, z};
    return m;
}

void Conversion() {
    sa::CollisionWorld world;
    world.AddBuilding({world.AddModel(Floor(500.0f, 0.0f)), sa::Matrix{}, true});
    const std::int32_t crateModel = world.AddModel(Crate());
    const std::int32_t near = world.AddDummy({crateModel, At(2.0f, 0.0f, 0.0f), true});
    const std::int32_t far = world.AddDummy({crateModel, At(200.0f, 0.0f, 0.0f), true});
    sa::SurfaceInfos surfaces;
    sa::PedPhysicsWorld physics(world, surfaces);
    sa::DummyObjects dummies;
    sa::DummyObjects::Placement p;
    p.entity = near;
    p.modelId = 1220;
    p.info.mass = 50.0f;
    p.info.uprootLimit = 1.0f;
    dummies.Add(p, world);
    p.entity = far;
    dummies.Add(p, world);
    Check(world.KindAt(near) == sa::CollisionWorld::EntityKind::Dummy, "placements start as dummies");

    sa::PedPhysicsState ped;
    sa::SetRotateZOnly(ped.matrix, -1.5707964f);
    ped.matrix.position = {0.0f, 0.0f, 1.0f};
    sa::DummyObjects::Inputs in;
    in.centre = ped.matrix.position;
    in.ped = &ped;
    // Slice 1 holds dummy pool slots 78..155: nothing of ours (slots 0 and 1 are in slice 0).
    in.frameCounter = 1;
    dummies.ManagePopulation(physics, in);
    Check(!dummies.IsObject(near), "outside its slice the dummy waits");
    in.frameCounter = 32;
    dummies.ManagePopulation(physics, in);
    Check(dummies.IsObject(near), "within 80 m the dummy becomes an object");
    Check(!dummies.IsObject(far), "200 m away it stays a dummy");
    Check(world.KindAt(near) == sa::CollisionWorld::EntityKind::Object && world.InWorld(near), "in the object lists");
    Check(!dummies.converted.empty() && dummies.converted.front() == near, "the host is told");
    Check(physics.Object(near).info.mass == 50.0f, "CObjectData::SetObjectData");

    // The ped walks into the crate now: the object collides (the dummy did not).
    ped.moveSpeed = {0.08f, 0.0f, 0.0f};
    for (int i = 0; i < 30; ++i) {
        sa::PedPhysicsFrameInput frame;
        frame.timeInMilliseconds = 1000u + static_cast<std::uint32_t>(i) * 20u;
        physics.ProcessWorldFrame(ped, frame);
        ped.moveSpeed.x = 0.08f;
    }
    bool touched = false;
    for (std::uint8_t i = 0; i < ped.numEntitiesCollided; ++i) {
        touched = touched || ped.collidedEntities[i] == near;
    }
    Check(touched || ped.matrix.position.x < 1.6f, "the ped meets the crate: x " + std::to_string(ped.matrix.position.x));

    // Far away again: the object returns to a dummy at its placement, unless the ped touches it.
    world.MutableMatrix(near).position = {2.5f, 0.3f, 0.0f}; // knocked a little
    in.centre = {300.0f, 0.0f, 1.0f};
    in.frameCounter = 0;
    sa::PedPhysicsState blocker = ped;
    blocker.matrix.position = {2.5f, 0.3f, 1.0f};
    in.ped = &blocker;
    dummies.ManagePopulation(physics, in);
    Check(dummies.IsObject(near), "a ped inside its bounding sphere keeps the object");
    in.ped = &ped;
    ped.matrix.position = {300.0f, 0.0f, 1.0f};
    dummies.ManagePopulation(physics, in);
    Check(!dummies.IsObject(near), "far from the player it becomes a dummy again");
    Check(world.KindAt(near) == sa::CollisionWorld::EntityKind::Dummy, "in the dummy lists");
    Check(world.BuildingAt(near).matrix.position.x == 2.0f && world.BuildingAt(near).matrix.position.y == 0.0f,
          "back at its placement (UpdateFromObject rewrites the frame from the dummy)");
    Check(sa::DummyObjects::FindDummyDistForModel(true) == 750.0f, "SAM sites are managed at 750 m");
}

// 80 m exactly is outside (squared distance >= limit squared).
void Boundary() {
    sa::CollisionWorld world;
    const std::int32_t crateModel = world.AddModel(Crate());
    const std::int32_t e = world.AddDummy({crateModel, At(80.0f, 0.0f, 0.0f), true});
    sa::SurfaceInfos surfaces;
    sa::PedPhysicsWorld physics(world, surfaces);
    sa::DummyObjects dummies;
    sa::DummyObjects::Placement p;
    p.entity = e;
    dummies.Add(p, world);
    sa::DummyObjects::Inputs in;
    dummies.ManageAll(physics, in);
    Check(!dummies.IsObject(e), "80 m exactly stays a dummy");
    in.centre = {0.01f, 0.0f, 0.0f};
    dummies.ManageAll(physics, in);
    Check(dummies.IsObject(e), "just inside becomes an object");
    sa::DummyObjects::Placement other;
    other.entity = world.AddDummy({crateModel, At(10.0f, 0.0f, 0.0f), true});
    other.area = 5;
    dummies.Add(other, world);
    dummies.ManageAll(physics, in);
    Check(!dummies.IsObject(other.entity), "another area's dummy stays");
}

}

int main() {
    Conversion();
    Boundary();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "dummy objects behaviour ok\n";
    return 0;
}
