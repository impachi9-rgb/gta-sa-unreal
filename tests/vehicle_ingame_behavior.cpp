#include "CarEnterExit.h"
#include "FollowCamera.h"
#include "HandlingData.h"
#include "PedPhysics.h"
#include "VehicleModel.h"
#include "VehiclePad.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <string>

// Behaviour checks of the vehicle parts the game side needs: the collision compile of
// vehicles/<name>.glb, UpdateWheelMatrix's wheel frames, the carcols.dat palette and the
// driver's CPad queries with the PC keyboard layout.
namespace {

int failures = 0;

void Check(bool ok, const std::string& message) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

bool Near(float a, float b, float tolerance = 1e-5f) { return std::fabs(a - b) <= tolerance; }

void CollisionCompile() {
    sa::VehicleCollisionFace a, b;
    // Corners within half a step of each other share a vertex; -0.5 / 128 rounds away from 0.
    a.corners = {sa::Vector3{0.f, 0.f, 0.f}, sa::Vector3{1.f, 0.f, 0.f}, sa::Vector3{0.f, 1.f, -0.5f / 128.f}};
    a.material = 7;
    a.lighting = 0xAB;
    b.corners = {sa::Vector3{1.001f, 0.f, 0.f}, sa::Vector3{0.f, 0.f, 0.002f}, sa::Vector3{1.f, 1.f, 0.f}};
    std::vector<sa::VehicleCollisionSphere> spheres(1);
    spheres[0].centre = {0.f, 2.f, 0.f};
    spheres[0].radius = 0.5f;
    spheres[0].surface = {63, 3, 0xBB, 20};
    sa::ColModel model;
    std::string error;
    Check(sa::BuildVehicleCollision({-1, -2, -3}, {1, 2, 3}, {0, 0, 0}, 4.f, spheres, {a, b}, model, &error),
          "two faces compile: " + error);
    Check(model.vertices.size() == 4, "corners on one step are welded (4 vertices)");
    Check(model.triangles.size() == 2 && model.triangles[1].a == 1 && model.triangles[1].b == 0 &&
              model.triangles[1].c == 3,
          "the second face reuses the first face's vertices in first-use order");
    Check(model.vertices[2].z == -1, "-0.5/128 rounds away from zero to -1 step");
    Check(model.triangles[0].material == 7 && model.triangles[0].light == 0xAB, "face surface and lighting kept");
    Check(model.spheres.size() == 1 && model.spheres[0].surface.flag == 3 && model.spheres[0].surface.light == 20,
          "sphere piece and light kept");
    Check(model.lines.empty() && model.sphereRadius == 4.f && model.boxMax.z == 3.f, "bounds as given, no lines");
    std::vector<sa::VehicleCollisionFace> many(81, a);
    Check(!sa::BuildVehicleCollision({}, {}, {}, 1.f, {}, many, model, &error), "more than 80 faces are refused");
}

void WheelFrames() {
    sa::VehiclePhysicsState car;
    car.wheelSizeFront = 0.7f;
    car.wheelSizeRear = 0.7f;
    car.wheelPosition = {-0.1f, -0.2f, -0.3f, -0.4f};
    car.wheelRotation = {1.f, 2.f, 3.f, 4.f};
    const float pi = 3.14159274f;
    // No steer: left wheels turned half way round, right wheels straight.
    Check(sa::VehicleWheelSteerAngle(car, sa::VehicleWheel::FrontLeft) == pi, "left wheel faces out without steer");
    Check(sa::VehicleWheelSteerAngle(car, sa::VehicleWheel::FrontRight) == 0.f, "right wheel straight without steer");
    car.steerAngle = 0.5f;  // turning left (positive)
    Check(Near(sa::VehicleWheelSteerAngle(car, sa::VehicleWheel::FrontLeft), 0.5f + pi), "inner left wheel full angle");
    Check(Near(sa::VehicleWheelSteerAngle(car, sa::VehicleWheel::FrontRight), 0.3f), "outer right wheel 0.6 of the angle");
    Check(sa::VehicleWheelSteerAngle(car, sa::VehicleWheel::RearRight) == 0.f, "rear wheels do not steer by default");
    car.steerAngle = -0.5f;
    Check(Near(sa::VehicleWheelSteerAngle(car, sa::VehicleWheel::FrontLeft), -0.3f + pi), "outer left wheel 0.6");
    Check(Near(sa::VehicleWheelSteerAngle(car, sa::VehicleWheel::FrontRight), -0.5f), "inner right wheel full");
    car.handlingFlags = 0x20;  // rear steer: front wheels lose the angle, rear wheels steer backwards
    Check(sa::VehicleWheelSteerAngle(car, sa::VehicleWheel::FrontRight) == 0.f, "0x20 stops the front wheels");
    Check(Near(sa::VehicleWheelSteerAngle(car, sa::VehicleWheel::RearRight), 0.5f), "0x20 rear right gets -steer, full on the inside");
    Check(Near(sa::VehicleWheelSteerAngle(car, sa::VehicleWheel::RearLeft), 0.3f + pi), "0x20 rear left x0.6 on the outside");
    car.handlingFlags = 0;
    car.steerAngle = 0.f;
    // Frame: dummy x, y, the wheel's z; scale width = front size / 0.7, radius 1.
    const sa::Matrix fl = sa::VehicleWheelMatrix(car, sa::VehicleWheel::FrontLeft, {-0.9f, 1.7f, -0.35f});
    Check(fl.position.x == -0.9f && fl.position.y == 1.7f && fl.position.z == -0.1f, "wheel position from dummy and z");
    const float width = std::sqrt(fl.right.x * fl.right.x + fl.right.y * fl.right.y + fl.right.z * fl.right.z);
    Check(Near(width, 1.f), "width scale 0.7 / 0.7");
    Check(Near(fl.right.x, -1.f, 1e-5f), "left wheel's x axis points out (rotated by pi)");
    car.wheelSizeRear = 0.35f;
    car.handlingFlags = 0x1000;  // narrow rear tyres
    const sa::Matrix rr = sa::VehicleWheelMatrix(car, sa::VehicleWheel::RearRight, {0.9f, -1.7f, -0.35f});
    const float radius = std::sqrt(rr.up.x * rr.up.x + rr.up.y * rr.up.y + rr.up.z * rr.up.z);
    const float rearWidth = std::sqrt(rr.right.x * rr.right.x + rr.right.y * rr.right.y + rr.right.z * rr.right.z);
    Check(Near(radius, 0.5f), "rear radius rear/front size");
    Check(Near(rearWidth, 0.65f * 0.5f), "rear width x0.65 for 0x1000, times the radius");
    // The spin turns about the wheel's x axis.
    car.handlingFlags = 0;
    car.wheelSizeRear = 0.7f;
    car.wheelRotation[2] = 1.5707964f;
    const sa::Matrix fr = sa::VehicleWheelMatrix(car, sa::VehicleWheel::FrontRight, {0.9f, 1.7f, -0.35f});
    Check(Near(fr.forward.z, 1.f, 1e-5f), "a quarter turn lifts the wheel's y axis to z");
    // Bug 98: a monster truck (subtype 1) keeps the tyre as wide as it is round (0x6AA5A8).
    car.wheelRotation[2] = 0.f;
    car.wheelSizeFront = car.wheelSizeRear = 1.5f;
    car.subTypeOverride = 1;
    car.handlingFlags = 0x0F00;
    const sa::Matrix monster = sa::VehicleWheelMatrix(car, sa::VehicleWheel::FrontRight, {1.2f, 1.9f, -0.5f});
    Check(Near(monster.right.x, 1.f) && Near(monster.forward.y, 1.f), "monster truck wheel: width 1, radius 1");
    car.subTypeOverride = 0;
    Check(Near(sa::VehicleWheelMatrix(car, sa::VehicleWheel::FrontRight, {1.2f, 1.9f, -0.5f}).right.x,
               1.5f / 0.7f * 0.65f), "an automobile's wheel is front size / 0.7 wide, with its tyre flags");
    car.handlingFlags = 0;
}

// Bug 107: the seat offset share while the enter and exit anims play (0x6513A0).
void LineUp() {
    Check(sa::LineUpSeatOffsetShare(351, 0.5f) == 1.f, "aligning stands the full seat offset out");
    Check(sa::LineUpSeatOffsetShare(355, 0.9f) == 1.f, "opening the door too");
    Check(sa::LineUpSeatOffsetShare(359, 0.25f) == 0.75f, "getting in takes it in");
    Check(sa::LineUpSeatOffsetShare(360, 1.f) == 0.f, "and ends in the seat");
    Check(sa::LineUpSeatOffsetShare(367, 0.f) == 0.f, "closing the door from inside sits in the seat");
    Check(sa::LineUpSeatOffsetShare(373, 0.5f) == 0.5f, "getting out takes it back out");
    Check(sa::LineUpSeatOffsetShare(359, 0.5f, false) == 0.f, "no anim, no offset");
}

void Palette() {
    const char* text =
        "# comment\n"
        "col\n"
        "0,0,0\t# 0 black\n"
        "245,245,245 # 1 white\n"
        "77.93,96 # typo line keeps the earlier fields\n"
        "end\n"
        "car\n"
        "greenwoo, 30,26, 77,26\n"
        "end\n";
    const auto palette = sa::LoadCarColourPalette(text);
    Check(palette.size() == 3, "three colours in the col block");
    Check(palette.size() == 3 && palette[1].red == 245 && palette[1].blue == 245, "white");
    Check(palette.size() == 3 && palette[2].red == 77 && palette[2].green == 245 && palette[2].blue == 245,
          "a line sscanf cannot finish keeps the fields of the line before");
}

void Pad() {
    sa::PadInput pad;
    sa::DrivingKeys keys;
    keys.accelerate = true;
    keys.steerLeft = true;
    keys.steerRight = true;
    keys.handbrake = true;
    pad.Update(sa::DrivingControllerState(keys));
    sa::VehiclePadInput in = sa::DriverPadInput(pad);
    Check(in.accelerate == 255 && in.brake == 0 && in.handbrake, "W and Space");
    Check(in.steerLeftRight == 0, "both steer keys cancel");
    keys.steerRight = false;
    keys.enterExit = true;
    pad.Update(sa::DrivingControllerState(keys));
    in = sa::DriverPadInput(pad);
    Check(in.steerLeftRight == -128, "A steers left (negative)");
    Check(sa::ExitVehicleJustDown(pad), "F just down");
    pad.Update(sa::DrivingControllerState(keys));
    Check(!sa::ExitVehicleJustDown(pad), "F held is not just down");
    Check(!sa::ExitVehicleJustDown(pad, true), "bDisablePlayerEnterCar");
    pad.disablePlayerControls = 1;
    in = sa::DriverPadInput(pad);
    Check(in.accelerate == 0 && in.steerLeftRight == 0 && !in.handbrake, "disabled controls read nothing");
    pad.disablePlayerControls = 0;
    pad.mode = 3;
    sa::ControllerState state;
    state.rightStickY = -100;
    pad.Update(state);
    Check(sa::GetAccelerate(pad) == 200 && sa::GetBrake(pad) == 0, "mode 3 accelerates with the right stick up");
    pad.mode = 0;
    keys = {};
    keys.lookLeft = true;
    keys.lookRight = true;
    pad.Update(sa::DrivingControllerState(keys));
    Check(sa::GetLookBehindForCar(pad) && !sa::GetLookLeft(pad) && !sa::GetLookRight(pad), "both look keys look behind");
}

}

// The car camera (Process_FollowCar_SA): behind the car after the reset, at the zoom's
// distance and pitch, swinging behind a car that turns, and the FOV widening with speed.
void FollowCar() {
    sa::FollowCamera camera;
    sa::FollowCarVehicle car;
    car.boxMin = {-1.17f, -3.09f, -0.5f};
    car.boxMax = {1.17f, 2.79f, 0.89f};
    car.lowestSphereZ = -0.5f;
    car.numContactWheels = 4;
    car.matrix.position = {10.f, 20.f, 13.f};
    sa::FollowCarInputs in;
    in.useMouse3rdPerson = true;
    sa::PadInput pad;
    pad.Update({});
    sa::FollowCameraOutputs out;
    for (int frame = 0; frame < 200; ++frame) {
        camera.UpdateCarZoom(0, false, false, in.timeStep); // CamControl's car zoom
        out = camera.ProcessCarFrame(pad, car, in, nullptr);
    }
    const auto& s = camera.State();
    Check(Near(s.carZoomSmoothed, 1.f), "zoom 2 smooths to its distance 1");
    const sa::Vector3 back{out.source.x - car.matrix.position.x, out.source.y - car.matrix.position.y,
                           out.source.z - car.matrix.position.z};
    Check(back.y < -5.f && std::fabs(back.x) < 0.01f, "the camera sits behind a car facing north");
    // Distance: zoom 1 + offset 1 + length 2 * 3.09 + rise (0.89 * 1.3 - 0.4).
    const float rise = 0.89f * 1.3f - 0.4f;
    const float expected = 1.f + 1.f + 2.f * 3.09f + rise;
    const float distance = std::sqrt(back.x * back.x + back.y * back.y + (back.z - rise) * (back.z - rise));
    Check(Near(distance, expected, 0.01f), "distance = zoom + offset + 2 x rear + rise: " + std::to_string(distance));
    Check(out.front.z < 0.f && Near(out.fov, 70.f), "looks slightly down at FOV 70");
    // The car turns to face east and drives: the camera swings round behind it.
    car.matrix.right = {0.f, -1.f, 0.f};
    car.matrix.forward = {1.f, 0.f, 0.f};
    car.moveSpeed = {0.6f, 0.f, 0.f};
    for (int frame = 0; frame < 400; ++frame) {
        car.matrix.position.x += car.moveSpeed.x;
        camera.UpdateCarZoom(0, false, false, in.timeStep); // CamControl's car zoom
        out = camera.ProcessCarFrame(pad, car, in, nullptr);
    }
    Check(out.front.x > 0.95f, "the camera ends behind the eastbound car");
    Check(out.fov > 70.f && out.fov <= 100.f, "speed widens the FOV");
    // The mouse turns the camera and holds it.
    in.mouseX = 100.f;
    const float beta = camera.State().beta;
    camera.UpdateCarZoom(0, false, false, in.timeStep); // CamControl's car zoom
    out = camera.ProcessCarFrame(pad, car, in, nullptr);
    Check(camera.State().beta != beta && camera.State().carMouseHold == 50.f, "the mouse turns and holds the camera");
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

// The car against objects: a lamp post with an uproot limit is knocked loose and joins the
// objects' moving list; a fixed object (mass 99999) stops the car like a wall.
void CarAgainstObjects() {
    sa::HandlingDataMgr handling;
    Check(handling.LoadHandlingData("LANDSTAL 1500 3500 2.0 0 0 -.1 75 .75 .8 .5 5 160 20 10 R P 8 .55 0 30 1.2 .1 5 .3 -.15 .5 0 .25 .5 20000 0 0 1 1 0\n"),
          "test handling loads");
    for (const bool fixed : {false, true}) {
        sa::CollisionWorld world;
        sa::SurfaceInfos surfaces;
        surfaces.LoadAdhesiveLimits("Rubber 4.0\nHard 3.0 2.0\nRoad 4.0 3.0 6.0\nLoose 3.0 3.0 2.0 1.0\n"
                                    "Sand 3.0 3.0 2.0 1.0 1.0\nWet 2.0 2.0 1.0 1.0 1.0 0.5\n");
        world.AddBuilding({world.AddModel(Box({-100, -100, -2}, {100, 100, 0})), sa::Matrix{}, true});
        sa::PedPhysicsWorld objects(world, surfaces);
        const sa::ColModel post = Box({-0.15f, -0.15f, 0.0f}, {0.15f, 0.15f, 4.0f});
        sa::Matrix at;
        at.position = {0.0f, 20.0f, 0.0f};
        const std::int32_t e = world.AddObject({world.AddModel(post), at, true});
        world.RemoveAndAddObject(e);
        sa::PedObjectInfo info;
        info.mass = fixed ? 99999.0f : 200.0f;
        info.turnMass = fixed ? 99999.0f : 400.0f;
        info.airResistance = 0.99f;
        info.elasticity = 0.1f;
        info.uprootLimit = fixed ? 0.0f : 100.0f;
        info.specialColResponseCase = 1;
        objects.SetObject(e, sa::MakePedPhysicsObject(1226, &info, post, false, true));
        sa::VehiclePhysicsWorld physics(world, surfaces);
        physics.objects = &objects;
        auto car = sa::MakeAutomobile(CarModel(), handling.Vehicles()[0], {0.0f, 0.0f, 0.9f}, 0.0f);
        car.moveSpeed = {0.0f, 0.4f, 0.0f};
        sa::VehicleFrameInput input;
        input.pad.accelerate = 255;
        for (int i = 0; i < 120; ++i) {
            input.timeInMilliseconds += 20;
            physics.ProcessFrame(car, input);
        }
        const auto& o = objects.Object(e);
        if (fixed) {
            Check(car.matrix.position.y < 18.5f && std::fabs(car.moveSpeed.y) < 0.01f, "a fixed object stops the car");
            Check((o.entityFlags & sa::PedEntityFlag::kIsStatic) != 0, "the fixed object stays");
        } else {
            Check((o.entityFlags & sa::PedEntityFlag::kIsStatic) == 0, "the lamp post is knocked loose");
            const auto moving = objects.MovingList();
            Check(std::find(moving.begin(), moving.end(), e) != moving.end(), "the loose post moves");
            Check(car.matrix.position.y > 20.0f, "the car drives on past the post");
        }
        Check(car.numEntitiesCollided > 0 || car.lastCollisionTime != 0, "the car records the object");
    }
}

// Bug 75: a breakable lamp post (damage effect 200) the car passes within the bounding spheres
// but without touching takes no damage. 0x54BD3C goes to the next entity without collision
// points, and the 50-damage smash of 0x54C6AE needs the car above the post's top. Driven
// through, the post is damaged.
void CarPassesLampPost() {
    sa::HandlingDataMgr handling;
    Check(handling.LoadHandlingData("LANDSTAL 1500 3500 2.0 0 0 -.1 75 .75 .8 .5 5 160 20 10 R P 8 .55 0 30 1.2 .1 5 .3 -.15 .5 0 .25 .5 20000 0 0 1 1 0\n"),
          "test handling loads");
    for (const float postX : {1.8f, 0.0f}) {
        sa::CollisionWorld world;
        sa::SurfaceInfos surfaces;
        surfaces.LoadAdhesiveLimits("Rubber 4.0\nHard 3.0 2.0\nRoad 4.0 3.0 6.0\nLoose 3.0 3.0 2.0 1.0\n"
                                    "Sand 3.0 3.0 2.0 1.0 1.0\nWet 2.0 2.0 1.0 1.0 1.0 0.5\n");
        world.AddBuilding({world.AddModel(Box({-100, -100, -2}, {100, 100, 0})), sa::Matrix{}, true});
        sa::PedPhysicsWorld objects(world, surfaces);
        // lamppost3: the model's origin is half way up (collision box z -3.87..4.26).
        const sa::ColModel post = Box({-0.15f, -0.15f, -3.9f}, {0.15f, 0.15f, 4.3f});
        sa::Matrix at;
        at.position = {postX, 20.0f, 3.9f};
        const std::int32_t e = world.AddObject({world.AddModel(post), at, true});
        world.RemoveAndAddObject(e);
        sa::PedObjectInfo info;
        info.mass = 200.0f;
        info.turnMass = 400.0f;
        info.airResistance = 0.99f;
        info.elasticity = 0.1f;
        info.uprootLimit = 240.0f;
        info.colDamageEffect = 200;
        info.colDamageMultiplier = 1.0f;
        objects.SetObject(e, sa::MakePedPhysicsObject(1226, &info, post, false, true));
        objects.Object(e).colDamageEffect = 200;
        sa::VehiclePhysicsWorld physics(world, surfaces);
        physics.objects = &objects;
        auto car = sa::MakeAutomobile(CarModel(), handling.Vehicles()[0], {0.0f, 0.0f, 0.9f}, 0.0f);
        car.moveSpeed = {0.0f, 0.4f, 0.0f};
        sa::VehicleFrameInput input;
        input.pad.accelerate = 255;
        for (int i = 0; i < 120; ++i) {
            input.timeInMilliseconds += 20;
            physics.ProcessFrame(car, input);
        }
        if (postX != 0.0f) {
            Check(objects.objectDamage.empty(), "a lamp post passed 0.55 m away takes no damage");
            Check(car.matrix.position.y > 20.0f, "the car drives past the post");
        } else {
            Check(!objects.objectDamage.empty(), "a lamp post driven into takes damage");
        }
    }
}

// The door ratio of CVehicle::ProcessOpenDoor and the place to open the driver door.
void EnterExit() {
    sa::VehicleAnimationGroup group;
    group.startTiming = {0.41f, 0.3f, 0.06f, 0.2f};
    group.endTiming = {0.8f, 0.45f, 0.43f, 0.43f};
    Check(sa::ProcessOpenDoorRatio(group, sa::CarDoorAnim::Open, 0.2f, 0.f) == 0.f, "shut before the open starts");
    Check(Near(sa::ProcessOpenDoorRatio(group, sa::CarDoorAnim::Open, 0.605f, 0.f), 0.5f), "half open mid-way");
    Check(sa::ProcessOpenDoorRatio(group, sa::CarDoorAnim::Open, 0.605f, 0.9f) < 0.f, "an open door is not shut back");
    Check(sa::ProcessOpenDoorRatio(group, sa::CarDoorAnim::Open, 0.9f, 0.f) == 1.f, "fully open after");
    Check(Near(sa::ProcessOpenDoorRatio(group, sa::CarDoorAnim::CloseDoorFromInside, 0.375f, 0.1f), 0.5f),
          "closing from inside sets the ratio");
    Check(sa::ProcessOpenDoorRatio(group, sa::CarDoorAnim::CloseFromOutside, 0.5f, 1.f) == 0.f, "closed after");
    // Bug 68: CAR_closedoor_RHS ends at 0.4 s inside the 0.3..0.45 window; its last step leaves
    // the door a third open and the finish callback shuts it.
    const float atEnd = sa::ProcessOpenDoorRatio(group, sa::CarDoorAnim::CloseDoorFromInside, 0.4f, 0.4f);
    Check(atEnd > 0.3f && atEnd < 0.4f, "CAR_closedoor_RHS ends with the door a third open");
    Check(sa::FinishedDoorAnimRatio(group, sa::CarDoorAnim::CloseDoorFromInside, atEnd) == 0.f,
          "the close-from-inside finish callback shuts the door");
    Check(sa::FinishedDoorAnimRatio(group, sa::CarDoorAnim::Open, 0.7f) == 1.f,
          "the open-from-outside finish callback opens it fully");
    Check(sa::FinishedDoorAnimRatio(group, sa::CarDoorAnim::GetOut, 0.5f) < 0.f &&
              sa::FinishedDoorAnimRatio(group, sa::CarDoorAnim::CloseFromOutside, 0.5f) < 0.f,
          "the get-out and close-from-outside callbacks leave the door");
    // The host reads the pair from CVehicleAnimGroupData::GetInOutTimings (VehicleDataInOutTiming):
    // the timing index of each door anim and the pair forms agree with the group forms.
    Check(sa::CarDoorAnimTimingIndex(sa::CarDoorAnim::Open) == 0 &&
              sa::CarDoorAnimTimingIndex(sa::CarDoorAnim::CloseDoorFromInside) == 1 &&
              sa::CarDoorAnimTimingIndex(sa::CarDoorAnim::GetOut) == 2 &&
              sa::CarDoorAnimTimingIndex(sa::CarDoorAnim::CloseFromOutside) == 3,
          "door anims read DOOR_TIME_OPEN_OUTSIDE, CLOSE_INSIDE, OPEN_INSIDE, CLOSE_OUTSIDE");
    const std::array<sa::VehicleAnimationGroup, 2> table{sa::VehicleAnimationGroup{}, group};
    for (const sa::CarDoorAnim anim : {sa::CarDoorAnim::Open, sa::CarDoorAnim::CloseDoorFromInside,
             sa::CarDoorAnim::GetOut, sa::CarDoorAnim::CloseFromOutside}) {
        const sa::VehicleInOutTiming timing = sa::VehicleDataInOutTiming(table, 1, sa::CarDoorAnimTimingIndex(anim));
        for (const float time : {0.f, 0.06f, 0.2f, 0.3f, 0.375f, 0.41f, 0.44f, 0.605f, 0.8f, 1.f}) {
            for (const float ratio : {0.f, 0.4f, 1.f}) {
                const float a = sa::ProcessOpenDoorRatio(group, anim, time, ratio);
                const float b = sa::ProcessOpenDoorRatio(timing, anim, time, ratio);
                Check(a == b || (a < 0.f && b < 0.f), "the timing pair gives the group's door ratio");
            }
            Check(sa::FinishedDoorAnimRatio(group, anim, time) == sa::FinishedDoorAnimRatio(timing, anim, time),
                  "the timing pair gives the group's finished ratio");
        }
    }
    sa::VehicleAnimationGroup late = group;
    late.endTiming[1] = 1.2f;
    Check(Near(sa::FinishedDoorAnimRatio(late, sa::CarDoorAnim::CloseDoorFromInside, 0.6f), 2.f / 9.f),
          "the callback passes time 1.0, not the window's end");
    Check(sa::CarDoorAngle(1.f, false) < 0.f && sa::CarDoorAngle(1.f, true) > 0.f, "left doors turn negative");
    {
        // CCarEnterExit::CarHasDoorToOpen (bug 272): open from 0.4 pi - 0.5 rad, either side.
        const float open = sa::CarDoorAngle(1.f, false);
        Check(sa::CarHasDoorToOpen(0.f, open, false), "a shut door has to be opened");
        Check(!sa::CarHasDoorToOpen(open, open, false), "a fully open door is not opened again");
        Check(!sa::CarHasDoorToOpen(sa::CarDoorAngle(1.f, true), sa::CarDoorAngle(1.f, true), false),
              "the right door's positive angle counts too");
        const float edge = -(1.2566371f - 0.5f);
        Check(!sa::CarHasDoorToOpen(edge, open, false), "|angle| equal to |open| - 0.5 is fully open");
        Check(sa::CarHasDoorToOpen(std::nextafter(edge, 0.f), open, false), "just short of it is not");
        Check(sa::CarHasDoorToOpen(sa::CarDoorAngle(0.6f, false), open, false), "a door 60% open is opened");
        Check(!sa::CarHasDoorToOpen(0.f, open, true), "a missing door has nothing to open");
        Check(sa::CarHasDoorToOpen(std::nanf(""), open, false), "a NaN angle is never fully open");
    }
    sa::Matrix m;
    m.position = {100.f, 200.f, 10.f};
    const sa::Vector3 door = sa::GetPositionToOpenCarDoor(m, {0.46f, -0.1f, -0.14f}, 0.22f, {0.95f, 0.49f, -0.35f}, false);
    Check(Near(door.x, 100.f - 0.68f - 0.95f, 1e-4f) && Near(door.y, 200.f - 0.1f - 0.49f, 1e-4f) &&
              Near(door.z, 10.f - 0.14f + 0.35f, 1e-4f),
          "driver door: seat pushed left by the seat offset, less the door offset");
}

int main() {
    CollisionCompile();
    WheelFrames();
    Palette();
    Pad();
    FollowCar();
    CarAgainstObjects();
    CarPassesLampPost();
    EnterExit();
    LineUp();
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "vehicle_ingame_behavior: all checks passed\n";
    return 0;
}
