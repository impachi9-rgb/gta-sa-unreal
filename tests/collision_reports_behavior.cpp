#include "AudioCollision.h"
#include "HandlingData.h"
#include "ObjectDamage.h"
#include "PedPhysics.h"
#include "VehicleModel.h"
#include "VehiclePhysics.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

// Bugs 169 and 170: the CAudioEngine::ReportCollision calls of the responses a car takes against
// a world object and a ped takes against a vehicle (docs/notes/collision-audio.ru.md):
// - CPhysical::ApplyCollision's one-body response (0x5435C0, report 0x543676) where a car hits
//   a static object that holds;
// - the hit that breaks a static object (0x548E80): ObjectDamage takes its collision away and
//   the response still reports, with m_fColDamageMultiplier / mass * intensity * 2;
// - the ped against a vehicle that turns (0x5492D7, reports 0x5496A1 / 0x5496D5);
// - the car is a vehicle (eEntityType 2, its model and entity) in all of these, as in its
//   reports against buildings.
namespace {

int failures = 0;

void Check(bool ok, const std::string& message) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

sa::ColModel Box(const sa::Vector3& lo, const sa::Vector3& hi) {
    sa::ColModel model;
    model.boxes.push_back({lo, hi, {1, 0, 0, 0}});
    model.boxMin = lo;
    model.boxMax = hi;
    model.sphereCentre = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2};
    const float dx = hi.x - lo.x, dy = hi.y - lo.y, dz = hi.z - lo.z;
    model.sphereRadius = std::sqrt(dx * dx + dy * dy + dz * dz) / 2;
    return model;
}

sa::VehicleModelSetup CarModel() {
    sa::VehicleModelSetup model;
    auto& col = model.collision;
    for (const float y : {-1.6f, 0.0f, 1.6f}) {
        for (const float x : {-0.6f, 0.6f}) {
            col.spheres.push_back({{x, y, 0.1f}, 0.5f, {63, 0, 0xFF, 0}});
        }
    }
    col.boxMin = {-1.1f, -2.5f, -0.5f};
    col.boxMax = {1.1f, 2.5f, 0.9f};
    col.sphereCentre = {0.0f, 0.0f, 0.2f};
    col.sphereRadius = 2.8f;
    model.wheelPositions = {sa::Vector3{-0.9f, 1.4f, -0.35f}, {-0.9f, -1.4f, -0.35f}, {0.9f, 1.4f, -0.35f},
                            {0.9f, -1.4f, -0.35f}};
    model.wheelSizeFront = 0.7f;
    model.wheelSizeRear = 0.7f;
    model.modelId = 400;
    return model;
}

std::uint64_t Handle(std::uint64_t type, std::int32_t id) { return (type << 32) | static_cast<std::uint32_t>(id); }

// A car drives at 0.4 into a static post (a lamp post's 200 kg) standing in its way.
struct PostRun {
    std::vector<sa::AudioCollisionReport> objectReports;  // the object world's queue
    std::vector<sa::AudioCollisionReport> carReports;     // the car's own queue
    std::vector<int> objectFrames;                        // the frame of each object report
    std::uint64_t carHandle{};
    std::uint64_t postHandle{};
    bool smashed{};
    bool damaged{};
};

PostRun DriveIntoPost(bool breakable, bool report) {
    PostRun run;
    sa::HandlingDataMgr handling;
    Check(handling.LoadHandlingData("LANDSTAL 1500 3500 2.0 0 0 -.1 75 .75 .8 .5 5 160 20 10 R P 8 .55 0 30 1.2 .1 5 .3 -.15 .5 0 .25 .5 20000 0 0 1 1 0\n"),
          "test handling loads");
    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    surfaces.LoadAdhesiveLimits("Rubber 4.0\nHard 3.0 2.0\nRoad 4.0 3.0 6.0\nLoose 3.0 3.0 2.0 1.0\n"
                                "Sand 3.0 3.0 2.0 1.0 1.0\nWet 2.0 2.0 1.0 1.0 1.0 0.5\n");
    world.AddBuilding({world.AddModel(Box({-100, -100, -2}, {100, 100, 0})), sa::Matrix{}, true});
    sa::PedPhysicsWorld objects(world, surfaces);
    objects.reportCollisionAudio = report;
    const sa::ColModel post = Box({-0.15f, -0.15f, 0.0f}, {0.15f, 0.15f, 4.0f});
    sa::Matrix at;
    at.position = {0.0f, 20.0f, 0.0f};
    const std::int32_t e = world.AddObject({world.AddModel(post), at, true});
    world.RemoveAndAddObject(e);
    sa::PedObjectInfo info;
    info.mass = 200.0f;
    info.turnMass = 400.0f;
    info.airResistance = 0.99f;
    info.elasticity = 0.1f;
    info.uprootLimit = 99999.0f;  // never knocked loose: the car takes the one-body response
    info.colDamageMultiplier = 1.0f;
    objects.SetObject(e, sa::MakePedPhysicsObject(1226, &info, post, false, true));
    if (breakable) {
        objects.Object(e).colDamageEffect = 200;  // breakable (lamp posts, signs)
        objects.Object(e).health = 1.0f;
        objects.objectDamager = [](std::int32_t) {
            sa::ObjectDamager d;
            d.kind = sa::ObjectDamager::Kind::Vehicle;
            d.modelId = 400;
            return d;
        };
    }
    sa::VehiclePhysicsWorld physics(world, surfaces);
    physics.objects = &objects;
    physics.reportCollisionAudio = report;
    auto car = sa::MakeAutomobile(CarModel(), handling.Vehicles()[0], {0.0f, 0.0f, 0.9f}, 0.0f);
    car.moveSpeed = {0.0f, 0.4f, 0.0f};
    run.carHandle = Handle(2, car.worldEntity);
    run.postHandle = Handle(4, e);
    sa::VehicleFrameInput input;
    input.pad.accelerate = 255;
    for (int i = 0; i < 120; ++i) {
        input.timeInMilliseconds += 20;
        physics.ProcessFrame(car, input);
        run.objectReports.insert(run.objectReports.end(), objects.collisionAudio.begin(), objects.collisionAudio.end());
        run.objectFrames.insert(run.objectFrames.end(), objects.collisionAudio.size(), i);
        objects.collisionAudio.clear();
        run.carReports.insert(run.carReports.end(), physics.collisionAudio.begin(), physics.collisionAudio.end());
        physics.collisionAudio.clear();
    }
    run.damaged = !objects.objectDamage.empty();
    run.smashed = (objects.Object(e).entityFlags & sa::PedEntityFlag::kUsesCollision) == 0;
    return run;
}

bool CarHitsPost(const sa::AudioCollisionReport& r, const PostRun& run) {
    return r.a.handle == run.carHandle && r.a.type == 2 && r.a.modelId == 400 && r.b.handle == run.postHandle &&
        r.b.type == 4 && r.b.modelId == 1226 && r.surfaceA == 63 && r.relVelSq == 1.0f && !r.forceOneShot &&
        !r.forceLooping;
}

void CarAgainstPost() {
    {
        const PostRun run = DriveIntoPost(false, true);
        Check(!run.smashed && !run.damaged, "a post without a damage effect holds");
        int hits = 0;
        for (const auto& r : run.objectReports) {
            if (CarHitsPost(r, run)) {
                ++hits;
                Check(r.impulse > 0.0f && std::isfinite(r.impulse), "the one-body hit has an impulse over the mass");
            } else {
                Check(false, "every report of the object world is the car against the post");
            }
        }
        Check(hits > 0, "the car against a static post reports the hit (0x543676)");
    }
    {
        const PostRun run = DriveIntoPost(true, true);
        Check(run.damaged && run.smashed, "a breakable post is smashed by the car");
        // Each collision point of the breaking hit takes the 0x548E80 branch: ObjectDamage returns
        // at once for the next points (no collision left) and the response reports again.
        int hits = 0;
        for (std::size_t i = 0; i < run.objectReports.size(); ++i) {
            hits += CarHitsPost(run.objectReports[i], run) ? 1 : 0;
            Check(run.objectFrames[i] == run.objectFrames.front(), "the breaking hit's reports are of one frame");
        }
        Check(hits > 0 && hits == static_cast<int>(run.objectReports.size()),
              "the hit that breaks the post reports (0x548E80): " + std::to_string(hits));
        if (!run.objectReports.empty()) {
            Check(run.objectReports.front().impulse > 0.0f, "the breaking hit has an impulse");
        }
    }
    {
        // Without reportCollisionAudio nothing is queued (the physics oracles stay as they were).
        const PostRun run = DriveIntoPost(true, false);
        Check(run.objectReports.empty() && run.carReports.empty(), "no reports while reporting is off");
    }
}

// The PedPhysicsWorld scene of ped_vehicles_behavior: a floor and a car-sized box of 1500 kg.
sa::ColModel BoxModel(sa::Vector3 lo, sa::Vector3 hi) {
    sa::ColModel model;
    const sa::Vector3 c[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z},
                              {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
    for (const auto& p : c) {
        sa::ColVertex v;
        v.x = static_cast<std::int16_t>(std::lround(p.x * 128.0f));
        v.y = static_cast<std::int16_t>(std::lround(p.y * 128.0f));
        v.z = static_cast<std::int16_t>(std::lround(p.z * 128.0f));
        model.vertices.push_back(v);
    }
    const int quads[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
    for (const auto& q : quads) {
        const auto a = static_cast<std::uint16_t>(q[0]), b = static_cast<std::uint16_t>(q[1]),
                   cc = static_cast<std::uint16_t>(q[2]), d = static_cast<std::uint16_t>(q[3]);
        model.triangles.push_back({a, d, cc, 0, 0});
        model.triangles.push_back({a, cc, b, 0, 0});
    }
    model.boxMin = lo;
    model.boxMax = hi;
    model.sphereCentre = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2};
    const float dx = hi.x - lo.x, dy = hi.y - lo.y, dz = hi.z - lo.z;
    model.sphereRadius = std::sqrt(dx * dx + dy * dy + dz * dz) / 2 + 0.01f;
    return model;
}

void PedAgainstCar() {
    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    sa::PedPhysicsWorld physics(world, surfaces);
    physics.reportCollisionAudio = true;
    world.AddBuilding({world.AddModel(BoxModel({-30, -30, -1}, {30, 30, 0})), {}, true});
    sa::Matrix m;
    m.position = {3.0f, 0.0f, 0.0f};
    const std::int32_t car = world.AddVehicle({world.AddModel(BoxModel({-0.95f, -2.3f, 0.15f}, {0.95f, 2.3f, 1.4f})), m, true});
    sa::PedPhysicsVehicle v;
    v.status = 4;
    v.mass = 1500.0f;
    v.turnMass = 1500.0f * 2.5f;
    v.elasticity = 0.05f;
    v.modelId = 400;
    physics.SetVehicle(car, v);
    sa::PedPhysicsState ped;
    sa::SetRotateZOnly(ped.matrix, -1.5707964f);  // faces +x, the car
    ped.matrix.position = {0.0f, 0.0f, 1.0f};
    ped.currentRotation = -1.5707964f;
    std::vector<sa::AudioCollisionReport> reports;
    for (int i = 0; i < 60; ++i) {
        sa::PedPhysicsFrameInput input;
        input.timeInMilliseconds = static_cast<std::uint32_t>(i * 20);
        input.rootShiftX = -std::sin(ped.currentRotation) * 0.09f;
        input.rootShiftY = std::cos(ped.currentRotation) * 0.09f;
        physics.ProcessFrame(ped, input);
        reports.insert(reports.end(), physics.collisionAudio.begin(), physics.collisionAudio.end());
        physics.collisionAudio.clear();
    }
    int pedFirst = 0, carFirst = 0;
    for (std::size_t i = 0; i < reports.size(); ++i) {
        const auto& r = reports[i];
        if (r.a.type == 3 && r.b.type == 2) {
            ++pedFirst;
            Check(r.b.handle == Handle(2, car) && r.b.modelId == 400, "the ped reports the car by its entity and model");
            Check(r.impulse > 0.0f, "the ped's impulse over its mass is positive");
            // 0x5496D5 follows with the two swapped and the surfaces swapped.
            const bool next = i + 1 < reports.size() && reports[i + 1].a.type == 2 && reports[i + 1].b.type == 3 &&
                reports[i + 1].surfaceA == r.surfaceB && reports[i + 1].surfaceB == r.surfaceA;
            Check(next, "the car's report follows the ped's (0x5496D5)");
        } else if (r.a.type == 2 && r.b.type == 3) {
            ++carFirst;
        }
    }
    Check(pedFirst > 0 && pedFirst == carFirst, "the ped walking into a car reports both sides (0x5496A1, 0x5496D5): " +
                                                   std::to_string(pedFirst) + " / " + std::to_string(carFirst));
}

}  // namespace

int main() {
    CarAgainstPost();
    PedAgainstCar();
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "collision_reports_behavior: all checks passed\n";
    return 0;
}
