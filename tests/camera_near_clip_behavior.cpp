#include "CameraCollision.h"
#include "CameraNearClip.h"
#include "CollisionWorld.h"
#include "FollowCamera.h"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

// Expectations derived from the gta_sa.exe 1.0 US disassembly of CCamera::ImproveNearClip
// (0x516B20), CalculateGroundHeight (0x514B80), CameraColDetAndReact's vehicle branch
// (0x5201F5..0x5203EE, 0x52046E) and CameraVehicleModeSpecialCases (0x50CDE0), on hand-made
// geometry: among it a locomotive in a tunnel (bug 12).
namespace {

int failures{};

void Check(bool condition, const std::string& what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Near(float a, float b, float tolerance = 1e-6f) { return std::fabs(a - b) <= tolerance; }
bool Centimetres(float plane, float expected) { return plane <= expected + 1e-6f && plane >= expected - 0.0101f; }

sa::ColBox Box(sa::Vector3 min, sa::Vector3 max) { return {min, max, {}}; }

// A straight tunnel along y: walls at |x| 4..5, a roof at z 6..7, 200 m long, open below.
sa::ColModel Tunnel() {
    sa::ColModel model;
    model.boxMin = {-5.f, -100.f, 0.f};
    model.boxMax = {5.f, 100.f, 7.f};
    model.sphereCentre = {0.f, 0.f, 3.5f};
    model.sphereRadius = 101.f;
    model.boxes.push_back(Box({-5.f, -100.f, 0.f}, {-4.f, 100.f, 7.f}));
    model.boxes.push_back(Box({4.f, -100.f, 0.f}, {5.f, 100.f, 7.f}));
    model.boxes.push_back(Box({-5.f, -100.f, 6.f}, {5.f, 100.f, 7.f}));
    return model;
}

// A freight locomotive: 3 m wide, 18 m long, 4.5 m tall, on rails at z = 0.
sa::FollowCarVehicle Locomotive(float y) {
    sa::FollowCarVehicle train;
    train.matrix.right = {1.f, 0.f, 0.f};
    train.matrix.forward = {0.f, 1.f, 0.f};
    train.matrix.up = {0.f, 0.f, 1.f};
    train.matrix.position = {0.f, y, 1.5f};
    train.moveSpeed = {0.f, 0.5f, 0.f};
    train.boxMin = {-1.5f, -9.f, -1.5f};
    train.boxMax = {1.5f, 9.f, 3.f};
    train.lowestSphereZ = -1.5f;
    train.modelId = 537;
    train.vehicleType = 6;
    train.vehicleSubType = 6;
    train.appearance = 1;
    train.numContactWheels = 4;
    return train;
}

class FlatGround final : public sa::NearClipEnvironment {
public:
    float ground{};
    sa::ColModel model;
    bool hasModel{};
    float GroundHeight() override { return ground; }
    bool PedHitModel(sa::ColModel& out) override {
        out = model;
        return hasModel;
    }
};

void TunnelChecks() {
    sa::CollisionWorld world;
    sa::CollisionWorld::Building tunnel;
    tunnel.model = world.AddModel(Tunnel());
    tunnel.matrix.position = {0.f, 100.f, 0.f};
    world.AddBuilding(tunnel);
    sa::CameraCollision cast(world);
    sa::FollowCamera camera;
    cast.camera = &camera;
    FlatGround ground;
    camera.nearClipEnvironment = &ground;
    sa::FollowCamera open;
    sa::PadInput pad;
    bool inside = true, openLeaves = false;
    float radius = 0.f, nearClip = 0.f;
    for (int frame = 0; frame < 150; ++frame) {
        const auto train = Locomotive(40.f + 0.5f * static_cast<float>(frame));
        sa::FollowCarInputs in;
        in.timeInMilliseconds = static_cast<std::uint32_t>(frame * 20);
        in.justSwitched = frame == 0;
        const auto out = camera.ProcessCarFrame(pad, train, in, &cast);
        const auto free = open.ProcessCarFrame(pad, train, in, nullptr);
        if (frame >= 30) {
            const sa::Vector3& s = out.source;
            inside = inside && std::fabs(s.x) < 4.f && s.z < 6.f && s.y > 0.f;
            openLeaves = openLeaves || std::fabs(free.source.x) >= 4.f || free.source.z >= 6.f || free.source.y <= 0.f;
        }
        radius = camera.State().lastCollisionRadius;
        nearClip = out.nearClip;
        Check(out.nearClipSet, "with an environment the car camera reports its near clip");
    }
    Check(openLeaves, "without the world the locomotive's camera leaves the tunnel (the test means something)");
    Check(inside, "with the cone cast the locomotive's camera stays inside the tunnel");
    // The car rows 9 + zoom (10..14) have a maximum of 0.65, the minimum of every sphere; after
    // a hit 0xB6EC6C holds that radius times the free fraction.
    Check(radius > 0.f && radius <= 0.65f, "the train's camera sphere is 0.65 in its car row");
    Check(nearClip >= 0.05f && nearClip <= 1.f, "the near clip stays between CameraColDetAndReact's and gCurDistForCam");

    // 0x52034B: a train's sphere is half the shortest side of its box (1.5 m) at most, an
    // automobile's (+0x594 = 0) the target's height over its lowest sphere (3 m here). Row 16
    // (maximum 3) shows the difference.
    sa::FollowCamera car;
    auto& s = car.State();
    s.colVarsIndex = 16;
    auto automobile = Locomotive(0.f);
    automobile.vehicleSubType = 0;
    automobile.vehicleType = 0;
    sa::FollowCameraOutputs out;
    sa::Vector3 source{0.f, -20.f, 6.f};
    car.CameraColDetAndReact(source, {0.f, 0.f, 3.f}, 1.f, nullptr, out, &automobile);
    const float automobileRadius = s.lastCollisionRadius;
    auto train = Locomotive(0.f);
    sa::FollowCamera trainCamera;
    trainCamera.State().colVarsIndex = 16;
    source = {0.f, -20.f, 6.f};
    trainCamera.CameraColDetAndReact(source, {0.f, 0.f, 3.f}, 1.f, nullptr, out, &train);
    Check(trainCamera.State().lastCollisionRadius == 1.5f, "a train's sphere is 1.5 m (half its width)");
    Check(automobileRadius > 1.5f, "an automobile with the same box keeps the larger sphere over its lowest sphere");
}

// Bug 12: a train's MODE_BEHINDCAR (3) looks behind (15.5 m, 0x5207C1) and to the sides (9 m,
// 0x520F17) as a car does, each with its cast (0x5206A7, 0x520E59). Nine metres to the side of
// the locomotive is past the tunnel's wall at |x| = 4.
void TunnelLookChecks() {
    sa::CollisionWorld world;
    sa::CollisionWorld::Building tunnel;
    tunnel.model = world.AddModel(Tunnel());
    tunnel.matrix.position = {0.f, 100.f, 0.f};
    world.AddBuilding(tunnel);
    sa::CameraCollision cast(world);
    for (int look = 0; look < 3; ++look) {
        sa::FollowCamera camera;
        cast.camera = &camera;
        sa::FollowCamera open;
        bool inside = true, openLeaves = false, flagged = false;
        float distance = 0.f;
        for (int frame = 0; frame < 90; ++frame) {
            const auto train = Locomotive(60.f + 0.5f * static_cast<float>(frame));
            sa::PadInput pad;
            if (frame >= 30) {
                // Held on both frames of the pad: 0 behind (L2 and R2), 1 left (L2), 2 right (R2).
                const bool left = look != 2, right = look != 1;
                pad.newState.leftShoulder2 = pad.oldState.leftShoulder2 = left ? 255 : 0;
                pad.newState.rightShoulder2 = pad.oldState.rightShoulder2 = right ? 255 : 0;
            }
            sa::FollowCarInputs in;
            in.mode = 3; // MODE_BEHINDCAR
            in.cameraMode = 3;
            in.timeInMilliseconds = static_cast<std::uint32_t>(frame * 20);
            in.justSwitched = frame == 0;
            const auto out = camera.ProcessCarFrame(pad, train, in, &cast);
            const auto free = open.ProcessCarFrame(pad, train, in, nullptr);
            if (frame >= 35) {
                const sa::Vector3& s = out.source;
                inside = inside && std::fabs(s.x) < 4.f && s.z < 6.f;
                openLeaves = openLeaves || std::fabs(free.source.x) >= 4.f || free.source.z >= 6.f;
                const auto& st = camera.State();
                flagged = look == 0 ? st.lookingBehind : look == 1 ? st.lookingLeft : st.lookingRight;
                const sa::Vector3 p = train.matrix.position;
                const sa::Vector3 f = free.source;
                distance = std::sqrt((f.x - p.x) * (f.x - p.x) + (f.y - p.y) * (f.y - p.y));
            }
        }
        const std::string name = look == 0 ? "behind" : look == 1 ? "left" : "right";
        Check(flagged, "train looks " + name + ": the look replaces the view");
        Check(inside, "train looks " + name + ": the cast keeps the camera inside the tunnel");
        if (look == 0) {
            // 15.5 m ahead of Process_FollowCar_SA's target, 0.2 up the forward axis.
            Check(Near(distance, 15.5f, 0.6f), "train looks behind from 15.5 m");
        } else {
            Check(Near(distance, 9.f, 0.01f), "train looks " + name + " from 9 m");
            Check(openLeaves, "train looks " + name + ": without the world the camera is past the wall");
        }
    }
}

void BikeChecks() {
    // 0x52046E: behind a bike the cast may come in to 0.05 and the near clip follows.
    class Wall final : public sa::CameraCollisionWorld {
    public:
        float minimum{};
        bool CameraConeCastVsWorldCollision(const sa::ColSphere&, const sa::ColSphere&, float& distance,
                                            float minDistance) override {
            minimum = minDistance;
            distance = 0.2f;
            return true;
        }
    } wall;
    sa::FollowCamera camera;
    camera.State().colVarsIndex = 10;
    sa::FollowCarVehicle bike;
    bike.vehicleType = 9;
    bike.vehicleSubType = 9;
    bike.boxMin = {-0.4f, -1.f, -0.5f};
    bike.boxMax = {0.4f, 1.f, 0.8f};
    sa::Vector3 source{0.f, -6.f, 2.f};
    sa::FollowCameraOutputs out;
    camera.CameraColDetAndReact(source, {0.f, 0.f, 1.f}, 1.f, &wall, out, &bike);
    Check(Near(wall.minimum, 0.05f), "a bike's cast may come in to 0.05");
    Check(out.nearClipSet && Near(out.nearClip, 0.05f), "below half the distance behind a bike the near clip is 0.05");
}

void ImproveChecks() {
    FlatGround env;
    sa::ImproveNearClipInputs in;
    in.source = {0.f, -20.f, 5.f};
    in.target = {0.f, 0.f, 3.f};
    in.curDistForCam = 1.f;
    in.hasVehicle = true;
    auto r = sa::ImproveNearClip(in, env);
    Check(r.set && r.nearClip == 1.f, "a camera farther than 10 m pulls the plane out to gCurDistForCam");
    in.curDistForCam = 0.2f;
    r = sa::ImproveNearClip(in, env);
    Check(!r.set && r.nearClip == 0.3f, "a pulled-in camera keeps the 0.3 plane");
    in.vehicleSubType = 3;
    r = sa::ImproveNearClip(in, env);
    Check(r.set && Near(r.nearClip, 0.1f), "a helicopter's pulled-in camera brings the plane in to 0.1");
    in.vehicleSubType = 4;
    in.curDistForCam = 1.f;
    env.ground = -100.f;
    r = sa::ImproveNearClip(in, env);
    // min(5 * 1, |source - target| * 0.1) = 2.01
    Check(r.set && Near(r.nearClip, std::sqrt(404.f) * 0.1f, 1e-5f), "a plane high up pushes the plane out by distance");

    // A standing ped 1 m in front of the camera: the plane stays clear of its spheres.
    sa::FollowCameraPed ped;
    ped.isStanding = true;
    in = {};
    in.source = {0.f, 0.f, 1.f};
    in.target = {0.f, 3.f, 1.f};
    in.front = {0.f, 1.f, 0.f};
    in.lastCollisionRadius = 0.65f;
    in.ped = &ped;
    env.hasModel = true;
    env.model.spheres.assign(12, sa::ColSphere{{0.f, 1.25f, 1.f}, 0.2f, {}});
    r = sa::ImproveNearClip(in, env);
    Check(r.set && Near(r.nearClip, 0.3f), "spheres beyond 0.3 leave the plane at its 0.3 maximum");
    env.model.spheres[4].centre.y = 0.45f;
    r = sa::ImproveNearClip(in, env);
    // The plane is truncated to whole centimetres, so it may come out a centimetre short.
    Check(Centimetres(r.nearClip, 0.25f), "the nearest sphere's front sets the plane (0.45 - 0.2)");
    env.model.spheres[4].surface.flag = 9;
    r = sa::ImproveNearClip(in, env);
    Check(Centimetres(r.nearClip, 0.05f), "the head keeps a second radius of room");
    env.model.spheres[4].centre.y = 0.1f;
    r = sa::ImproveNearClip(in, env);
    Check(Centimetres(r.nearClip, 0.02f), "a sphere at the camera clamps the plane to 0.02");
    env.hasModel = false;
    r = sa::ImproveNearClip(in, env);
    Check(!r.set && r.pedHitModelMissing, "without the ped's hit model nothing is set and it is reported");
}

void GroundChecks() {
    sa::CollisionWorld world;
    sa::ColModel block;
    block.boxMin = {-5.f, -5.f, -2.f};
    block.boxMax = {5.f, 5.f, 2.f};
    block.sphereCentre = {};
    block.sphereRadius = 8.f;
    block.boxes.push_back(Box(block.boxMin, block.boxMax));
    sa::CollisionWorld::Building b;
    b.model = world.AddModel(block);
    b.matrix.position = {100.f, 100.f, 12.f};
    world.AddBuilding(b);
    sa::CameraGroundHeightState state;
    const float ground = sa::CalculateGroundHeight(state, world, {100.f, 100.f, 40.f}, 0);
    Check(ground == 10.f, "the ground is the hit model's bottom (12 - 2)");
    Check(sa::CalculateGroundHeight(state, world, {100.f, 100.f, 40.f}, 1) == 14.f, "type 1 is the hit height");
    Check(sa::CalculateGroundHeight(state, world, {100.f, 100.f, 40.f}, 2) == 14.f, "type 2 is the model's top");
    // Within 20 m the cache answers; beyond, a new line misses and keeps the old results.
    Check(sa::CalculateGroundHeight(state, world, {115.f, 100.f, 40.f}, 0) == 10.f, "within 20 m the cache answers");
    Check(sa::CalculateGroundHeight(state, world, {300.f, 300.f, 40.f}, 0) == 10.f && state.position.x == 300.f,
          "a missed line keeps the last ground but moves the cache");
}

void SpecialCaseChecks() {
    sa::CollisionWorld world;
    sa::CameraCollision cast(world);
    cast.extraEntitiesToIgnore = {3};
    cast.VehicleModeSpecialCases({0.f, 0.3f, 0.f}, 7);
    Check(!cast.collideWithObjects && !cast.collideWithPeds && cast.collideWithVehicles && cast.collideWithBuildings,
          "above 0.2 of speed the camera passes through objects and peds");
    Check(cast.vehicleRelativeSpeed == 1.f && cast.extraEntitiesToIgnore.size() == 2 && cast.extraEntitiesToIgnore[1] == 7,
          "the towed vehicle joins the extra entities");
    cast.VehicleModeSpecialCases({0.f, 0.2f, 0.f}, -1);
    Check(cast.collideWithObjects && cast.collideWithPeds, "at 0.2 or less objects and peds stop the camera again");
    cast.collideWithObjects = false;
    cast.PedModeSpecialCases();
    Check(cast.collideWithObjects && cast.collideWithPeds && cast.collideWithVehicles, "the ped cameras set the flags again");
}

}

int main() {
    TunnelChecks();
    TunnelLookChecks();
    BikeChecks();
    ImproveChecks();
    GroundChecks();
    SpecialCaseChecks();
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "camera near clip behaviour: all checks passed\n";
    return 0;
}
