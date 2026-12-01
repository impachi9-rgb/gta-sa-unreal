// Behaviour of CObject::ObjectDamage in the world (ObjectDamage.h): the lamp post row of
// object.dat with its breaking columns, the lamp post test of CObject::Init, a lamp post that
// a hard hit breaks (BreakManager pieces, no collision, out of the moving list) and a lighter
// one that leaves it standing, and the call the collision code makes when the host has set
// PedPhysicsWorld::objectDamager. A smashed object's dummy makes a whole object again.
#include "DummyObjects.h"
#include "ObjectDamage.h"
#include "ObjectData.h"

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

sa::ColModel Pole() {
    sa::ColModel m;
    m.spheres.push_back({{0.0f, 0.0f, 0.3f}, 0.3f, {0, 0, 0xFF, 0}});
    m.boxes.push_back({{-0.15f, -0.15f, 0.0f}, {0.15f, 0.15f, 6.0f}, {0, 0, 0xFF, 0}});
    m.boxMin = {-0.3f, -0.3f, 0.0f};
    m.boxMax = {0.3f, 0.3f, 6.0f};
    m.sphereCentre = {0.0f, 0.0f, 3.0f};
    m.sphereRadius = 3.1f;
    return m;
}

const char* kLampRow =
    "lamppost3,\t\t700.0,\t\t6000.0\t\t0.99,\t\t0.05,\t\t50.0,\t\t240.0,\t1.0,\t200,\t1,\t0,\t0,\t0,\t0.0, 0.0, "
    "0.0,\t\tnone\t\t\t100.0, \t0.0, \t0.0, \t0.1, \t0.07,\t0,\t1\n";

void Data() {
    const auto rows = sa::LoadObjectData(kLampRow);
    const auto row = rows.find("lamppost3");
    Check(row != rows.end(), "the lamp post row loads");
    if (row == rows.end()) {
        return;
    }
    const sa::PedObjectInfo& info = row->second;
    Check(info.uprootLimit == 240.0f && info.colDamageEffect == 200 && info.specialColResponseCase == 1,
          "uproot 240, breakable, lamp post response");
    Check(info.fxType == 0 && info.fxName == "none" && info.smashMultiplier == 100.0f, "no effect, smash 100");
    Check(info.breakVelocity.z == 0.1f && info.breakVelocityRand == 0.07f && info.sparksOnImpact == 1,
          "break velocity (0, 0, 0.1), rand 0.07, sparks");
    // A short row (13 columns) keeps the rest zero, as the zeroed record under sscanf.
    const auto shortRows = sa::LoadObjectData("crate 50 100 0.99 0.1 50 0 1 0 2 0 0 0\n");
    Check(shortRows.count("crate") && shortRows.at("crate").smashMultiplier == 0.0f, "a short row");

    Check(sa::IsLampPostModelName("LampPost3") && sa::IsLampPostModelName("mlamppost"), "listed lamp posts");
    Check(!sa::IsLampPostModelName("trafficlight1"), "MI_TRAFFICLIGHTS is not in CObject::Init's list");
    Check(sa::IsLampPostModel("trafficlight1", true, 0x2000), "but a tree-flagged atomic is (SwaysInWind)");
    Check(!sa::IsLampPostModel("trafficlight1", false, 0x2000), "a clump never sways");
    Check(sa::IdeSwaysInWind(0x4000) && !sa::IdeSwaysInWind(0x200) && sa::IdeSwaysInWind(0x2000 | 0x200) &&
              !sa::IdeSwaysInWind(0x2000 | 0x100000),
          "palm sways, glass does not; the tree bit is applied after glass and before the tag bit");
}

void Breaking() {
    const auto rows = sa::LoadObjectData(kLampRow);
    const sa::PedObjectInfo info = rows.at("lamppost3");
    sa::ObjectDamager car;
    car.kind = sa::ObjectDamager::Kind::Vehicle;
    car.modelId = 400;
    car.isPlayerVehicle = true;

    sa::PedPhysicsObject light = sa::MakePedPhysicsObject(1226, &info, Pole(), false, true);
    sa::ObjectDamageResult r = sa::ObjectDamage(light, 100.0f, true, car, 50);
    Check(!r.destroyed && light.health == 900.0f && (light.entityFlags & sa::PedEntityFlag::kUsesCollision) != 0,
          "100 takes health and leaves the lamp post standing");
    Check(light.lastWeaponDamage == 50, "m_nLastWeaponDamage");

    light.entityFlags &= ~sa::PedEntityFlag::kIsStatic; // already knocked loose and moving
    r = sa::ObjectDamage(light, 240.0f, true, car, 50);
    Check(r.destroyed && r.breakObject && !r.breakJustFaces, "over 150 it breaks into pieces (not just faces)");
    Check(r.removeFromMovingList && r.deleteRwObject && !r.explode, "out of the moving list, model deleted");
    Check((light.entityFlags & (sa::PedEntityFlag::kUsesCollision | sa::PedEntityFlag::kIsVisible)) == 0 &&
              (light.entityFlags & sa::PedEntityFlag::kIsStatic) != 0 && light.health == 0.0f,
          "no collision, invisible, static, no health");
    Check((light.objectFlags & sa::PedObjectFlag::kIsBroken) != 0 &&
              (light.physicalFlags & sa::PedPhysicalFlag::kExplosionProof) != 0,
          "bIsBroken, explosion proof");
    r = sa::ObjectDamage(light, 1000.0f, true, car, 50);
    Check(!r.destroyed && !r.breakObject, "a broken object takes no more damage (no collision)");

    sa::PedPhysicsObject forklifted = sa::MakePedPhysicsObject(1226, &info, Pole(), false, true);
    car.modelId = 530;
    r = sa::ObjectDamage(forklifted, 500.0f, true, car, 50);
    Check(!r.destroyed && forklifted.health == 500.0f, "the forklift only takes health");
}

void InTheWorld() {
    const auto rows = sa::LoadObjectData(kLampRow);
    sa::CollisionWorld world;
    const std::int32_t model = world.AddModel(Pole());
    sa::Matrix at;
    at.position = {3.0f, 0.0f, 0.0f};
    const std::int32_t e = world.AddDummy({model, at, true});
    sa::SurfaceInfos surfaces;
    sa::PedPhysicsWorld physics(world, surfaces);
    sa::DummyObjects dummies;
    sa::DummyObjects::Placement p;
    p.entity = e;
    p.modelId = 1226;
    p.info = rows.at("lamppost3");
    p.lampPost = true;
    dummies.Add(p, world);
    sa::DummyObjects::Inputs in;
    in.centre = {0.0f, 0.0f, 1.0f};
    dummies.ManageAll(physics, in);
    Check(dummies.IsObject(e), "the lamp post is an object near the player");
    Check((physics.Object(e).objectFlags & sa::PedObjectFlag::kIsLampPost) != 0, "bIsLampPost");

    // Unset hook: the event alone (the oracles).
    sa::ReportObjectDamage(physics, {e, 300.0f, {}, {}, 50, -3});
    Check(physics.objectDamage.size() == 1 && !physics.objectDamage[0].applied && world.BuildingAt(e).usesCollision,
          "without objectDamager nothing is applied");
    physics.objectDamage.clear();

    physics.objectDamager = [](std::int32_t id) {
        sa::ObjectDamager d;
        d.kind = id == -3 ? sa::ObjectDamager::Kind::Vehicle : sa::ObjectDamager::Kind::None;
        d.isPlayerVehicle = id == -3;
        return d;
    };
    physics.Object(e).entityFlags &= ~sa::PedEntityFlag::kIsStatic;
    physics.AddToMovingList(e);
    sa::ReportObjectDamage(physics, {e, 300.0f, {}, {}, 50, -3});
    Check(physics.objectDamage.size() == 1 && physics.objectDamage[0].applied &&
              physics.objectDamage[0].result.breakObject,
          "with objectDamager the lamp post breaks at once");
    Check(!world.BuildingAt(e).usesCollision, "the world entity stops colliding");
    bool moving = false;
    for (std::int32_t m : physics.MovingList()) {
        moving = moving || m == e;
    }
    Check(!moving, "and leaves the moving list");

    // Far away it becomes a dummy, and near again a whole lamp post.
    in.centre = {300.0f, 0.0f, 1.0f};
    dummies.ManageAll(physics, in);
    Check(!dummies.IsObject(e), "far away a dummy again");
    in.centre = {0.0f, 0.0f, 1.0f};
    dummies.ManageAll(physics, in);
    Check(dummies.IsObject(e) && world.BuildingAt(e).usesCollision && physics.Object(e).health == 1000.0f,
          "the dummy makes a whole lamp post again");

    // CIplStore::RemoveIpl: the object and its dummy leave the world; the pool slot is free again.
    dummies.Remove(e, world, &physics);
    Check(!world.InWorld(e) && !dummies.IsObject(e), "removed with its IPL");
    const std::int32_t again = world.AddDummy({model, at, true});
    p.entity = again;
    dummies.Add(p, world);
    dummies.ManageAll(physics, in);
    Check(dummies.IsObject(again), "a new placement takes the freed slot");
}

}

int main() {
    Data();
    Breaking();
    InTheWorld();
    if (failures != 0) {
        return 1;
    }
    std::cout << "object damage behaviour ok\n";
    return 0;
}
