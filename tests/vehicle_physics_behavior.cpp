#include "VehiclePhysics.h"
#include "WaterLevel.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

// Behaviour checks of the automobile physics on synthetic geometry, and with a fixture from
// tools/prepare_vehicle_oracle.py a frame-by-frame comparison with gta_sa.exe 1.0 US run in
// Unicorn. Arguments for the comparison: fixture file, converted content folder.
namespace {

int failures = 0;

void Check(bool ok, const std::string& message) {
    if (!ok && failures++ < 40) {
        std::cerr << "FAIL: " << message << '\n';
    }
}

std::string Hex(float v) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%08x", std::bit_cast<std::uint32_t>(v));
    return buffer;
}

std::string HexU(std::uint32_t v) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%08x", v);
    return buffer;
}

float F(std::istream& in) {
    std::string token;
    in >> token;
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(token, nullptr, 16)));
}

sa::Vector3 V(std::istream& in) {
    const float x = F(in);
    const float y = F(in);
    const float z = F(in);
    return {x, y, z};
}

std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// The state line of tools/prepare_vehicle_oracle.py (VehicleOracle.state).
std::string Serialise(const sa::VehiclePhysicsState& c) {
    std::ostringstream out;
    const auto v3 = [&](const sa::Vector3& v) { out << Hex(v.x) << ' ' << Hex(v.y) << ' ' << Hex(v.z) << ' '; };
    v3(c.matrix.right);
    v3(c.matrix.forward);
    v3(c.matrix.up);
    v3(c.matrix.position);
    v3(c.moveSpeed);
    v3(c.turnSpeed);
    v3(c.frictionMoveSpeed);
    v3(c.frictionTurnSpeed);
    v3(c.centreOfMass);
    out << HexU(c.entityFlags) << ' ' << HexU(c.physicalFlags) << ' ' << HexU(c.vehicleFlags) << ' '
        << HexU(c.vehicleLowerFlags) << ' ';
    for (const float f : c.wheelsSuspensionCompression) out << Hex(f) << ' ';
    for (const float f : c.wheelsSuspensionCompressionPrev) out << Hex(f) << ' ';
    for (const float f : c.wheelCounts) out << Hex(f) << ' ';
    for (const auto& p : c.wheelColPoint) {
        v3(p.point);
        v3(p.normal);
        out << int{p.surfaceA} << ' ' << int{p.pieceA} << ' ' << int{p.lightingA} << ' ' << int{p.surfaceB} << ' '
            << int{p.pieceB} << ' ' << int{p.lightingB} << ' ' << Hex(p.depth) << ' ';
    }
    for (const float f : c.wheelRotation) out << Hex(f) << ' ';
    for (const float f : c.wheelPosition) out << Hex(f) << ' ';
    for (const float f : c.wheelSpeed) out << Hex(f) << ' ';
    for (const auto s : c.wheelStates) out << s << ' ';
    out << Hex(c.steerAngle) << ' ' << Hex(c.secondSteerAngle) << ' ' << Hex(c.gasPedal) << ' ' << Hex(c.brakePedal)
        << ' ';
    out << int{c.currentGear} << ' ' << Hex(c.gearChangeCount) << ' ' << Hex(c.wheelSpinForAudio) << ' '
        << Hex(c.inertiaValue1) << ' ' << Hex(c.inertiaValue2) << ' ';
    for (const float f : c.wheelCounts) out << Hex(f) << ' ';
    out << Hex(c.brakeCount) << ' ';
    out << int{c.numContactWheels} << ' ' << int{c.numDriveWheelsOnGround} << ' '
        << int{c.numDriveWheelsOnGroundLastFrame} << ' ' << int{c.fakePhysics} << ' ';
    out << Hex(c.carTraction) << ' ' << Hex(c.tireTemperature) << ' ';
    out << int{c.numEntitiesCollided};
    for (const auto e : c.collidedEntities) out << ' ' << e;
    out << ' ' << c.lastCollisionTime << ' ' << Hex(c.damageIntensity) << ' ' << c.damageEntity << ' '
        << c.pieceType << ' ';
    v3(c.lastCollisionImpactVelocity);
    v3(c.lastCollisionPosn);
    out << Hex(c.movingSpeed) << ' ';
    out << int{c.contactSurface} << ' ' << c.entityWeAreOn << ' ' << int{c.doingBurnout} << ' ';
    out << Hex(c.buoyancyConstant) << ' ' << Hex(c.frontHeightAboveRoad) << ' ' << Hex(c.rearHeightAboveRoad) << ' '
        << Hex(c.rawSteerAngle) << ' ';
    for (const auto l : c.collisionLighting) out << int{l} << ' ';
    for (const auto s : c.wheelSkidmarkType) out << s << ' ';
    out << int{c.autoFlags};
    if (c.IsQuad()) {
        // CQuadBike's m_rideAnimData.m_fAnimLean and lean input (the oracle's quad scenes).
        out << " q " << Hex(c.quad.animLean) << ' ' << Hex(c.quad.leanInput);
    }
    return out.str();
}

std::string FirstDifference(const std::string& a, const std::string& b) {
    std::istringstream sa_(a), sb(b);
    std::string ta, tb;
    for (int i = 0; sa_ >> ta && sb >> tb; ++i) {
        if (ta != tb) {
            return "token " + std::to_string(i) + " port " + ta + " exe " + tb;
        }
    }
    return "length";
}

// A handling line of the handling.cfg layout with values of this test; the loader accepts only
// identifiers of its fixed table, so the line borrows LANDSTAL.
std::string HandlingLine(char drive) {
    return std::string("LANDSTAL 1500 3500 2.0 0 0 -.1 75 .75 .8 .5 5 160 20 10 ") + drive +
        " P 8 .55 0 30 1.2 .1 5 .3 -.15 .5 0 .25 .5 20000 0 0 1 1 0";
}

struct Scene {
    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    Scene() {
        // Every surface is in adhesion group 0 without surfinfo.dat: one table entry matters.
        surfaces.LoadAdhesiveLimits("Rubber 4.0\nHard 3.0 2.0\nRoad 4.0 3.0 6.0\nLoose 3.0 3.0 2.0 1.0\n"
                                    "Sand 3.0 3.0 2.0 1.0 1.0\nWet 2.0 2.0 1.0 1.0 1.0 0.5\n");
    }
    void Box(const sa::Vector3& lo, const sa::Vector3& hi) {
        sa::ColModel model;
        model.boxes.push_back({lo, hi, {1, 0, 0, 0}});
        model.boxMin = lo;
        model.boxMax = hi;
        model.sphereCentre = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2};
        const float dx = hi.x - lo.x, dy = hi.y - lo.y, dz = hi.z - lo.z;
        model.sphereRadius = std::sqrt(dx * dx + dy * dy + dz * dz) / 2;
        world.AddBuilding({world.AddModel(model), sa::Matrix{}, true});
    }
};

sa::VehicleModelSetup TestModel() {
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

// CQuadBike (VehiclePhysicsControl.cpp): the rider's lean input, its push on the nose at speed,
// the driver leaving and a car without the quad's control left alone.
void QuadBehaviour(const sa::VehicleHandling& h) {
    Scene scene;
    scene.Box({-400.0f, -400.0f, -2.0f}, {400.0f, 400.0f, 0.0f});
    sa::VehiclePhysicsWorld physics(scene.world, scene.surfaces);
    sa::BikeHandling bike;
    bike.vehicleId = 170;
    bike.leanForwardCOM = 0.14f;
    bike.leanForwardForce = 0.04f;
    bike.leanBackCOM = 0.14f;
    bike.leanBackForce = 0.08f;
    bike.fullAnimationLean = 0.74f;
    bike.desiredLean = 0.88f;
    bike.wheelieAngle = 0.7f;
    bike.stoppieAngle = -0.57f;
    const auto make = [&](bool quad) {
        auto car = sa::MakeAutomobile(TestModel(), h, {0.0f, 0.0f, 1.2f}, 0.0f);
        if (quad) {
            sa::MakeQuadBike(car, bike);
        }
        return car;
    };
    auto quad = make(true);
    Check(quad.IsQuad() && quad.subTypeOverride == 2, "MakeQuadBike sets VEHICLE_QUAD");
    sa::VehicleFrameInput input;
    for (int i = 0; i < 100; ++i) {
        input.timeInMilliseconds += 20;
        physics.ProcessFrame(quad, input);
    }
    Check(quad.numContactWheels == 4 && quad.quad.leanInput == 0.0f, "the quad rests without a lean");
    // 0x6CE1CE: one step of 1 closes 0.2 of the gap to -ud/128.
    input.pad.steerUpDown = 128;
    input.timeInMilliseconds += 20;
    physics.ProcessFrame(quad, input);
    Check(quad.quad.leanInput == -0.2f, "the lean moves by 0.2 of the gap per step");
    for (int i = 0; i < 60; ++i) {
        input.timeInMilliseconds += 20;
        physics.ProcessFrame(quad, input);
    }
    Check(quad.quad.leanInput >= -1.0f && quad.quad.leanInput < -0.99f, "the lean settles at -1");
    input.pad.disablePlayerControls = true;
    input.timeInMilliseconds += 20;
    physics.ProcessFrame(quad, input);
    Check(quad.quad.leanInput == 0.0f, "disabled controls clear the lean");
    // Leaning back at speed with the gas on lifts the nose more than sitting upright.
    const auto pitchAfter = [&](std::int16_t upDown) {
        auto q = make(true);
        sa::VehicleFrameInput in;
        for (int i = 0; i < 100; ++i) {
            in.timeInMilliseconds += 20;
            physics.ProcessFrame(q, in);
        }
        in.pad.accelerate = 255;
        float highest = -1.0f;
        for (int i = 0; i < 120; ++i) {
            in.pad.steerUpDown = i >= 60 ? upDown : 0;
            in.timeInMilliseconds += 20;
            physics.ProcessFrame(q, in);
            if (i >= 60) {
                highest = std::max(highest, q.matrix.forward.z);
            }
        }
        return highest;
    };
    Check(pitchAfter(128) > pitchAfter(0), "leaning back lifts the nose");
    // The driver getting out: the handbrake, full brake, no gas, and the lean stays.
    input.pad = {};
    input.pad.accelerate = 255;
    input.driverLeaving = true;
    input.timeInMilliseconds += 20;
    physics.ProcessFrame(quad, input);
    Check(quad.IsHandbrakeOn() && quad.brakePedal == 1.0f && quad.gasPedal == 0.0f, "a leaving driver brakes the quad");
    // A car keeps CAutomobile's control: the quad's fields stay untouched.
    auto car = make(false);
    sa::VehicleFrameInput carInput;
    carInput.pad.steerUpDown = 128;
    for (int i = 0; i < 20; ++i) {
        carInput.timeInMilliseconds += 20;
        physics.ProcessFrame(car, carInput);
    }
    Check(!car.IsQuad() && car.quad.leanInput == 0.0f && car.quad.animLean == 0.0f, "a car has no quad lean");
}

void Behaviour() {
    sa::HandlingDataMgr handling;
    Check(handling.LoadHandlingData(HandlingLine('R') + "\n"), "test handling loads");
    const sa::VehicleHandling& h = handling.Vehicles()[0];
    Scene scene;
    scene.Box({-200.0f, -200.0f, -2.0f}, {200.0f, 200.0f, 0.0f});
    scene.Box({-200.0f, 120.0f, 0.0f}, {200.0f, 125.0f, 4.0f}); // a wall ahead
    sa::VehiclePhysicsWorld physics(scene.world, scene.surfaces);
    auto car = sa::MakeAutomobile(TestModel(), h, {0.0f, 0.0f, 1.2f}, 0.0f);
    Check(car.collision.lines.size() == 4, "four suspension lines");
    Check(car.collision.lines[0].start.z == -0.35f + 0.3f, "line starts at the upper limit");
    Check(car.suspensionSpringLength[0] == 0.3f - -0.15f, "spring length is upper minus lower");
    sa::VehicleFrameInput input;
    for (int i = 0; i < 100; ++i) {
        input.timeInMilliseconds += 20;
        physics.ProcessFrame(car, input);
    }
    Check(car.numContactWheels == 4, "the car stands on four wheels");
    Check(std::fabs(car.moveSpeed.x) < 1e-3f && std::fabs(car.moveSpeed.y) < 1e-3f, "the car rests");
    const float rest = car.matrix.position.z;
    Check(rest > 0.4f && rest < 1.2f, "the body hangs on the springs");
    input.pad.accelerate = 255;
    for (int i = 0; i < 100; ++i) {
        input.timeInMilliseconds += 20;
        physics.ProcessFrame(car, input);
    }
    Check(car.moveSpeed.y > 0.2f, "full gas accelerates forward");
    Check(car.currentGear >= 2, "the gearbox shifts up");
    Check(car.wheelRotation[1] != 0.0f, "the driven wheels turn");
    input.pad.accelerate = 0;
    input.pad.brake = 255;
    const float before = car.moveSpeed.y;
    for (int i = 0; i < 20; ++i) {
        input.timeInMilliseconds += 20;
        physics.ProcessFrame(car, input);
    }
    Check(car.moveSpeed.y < before, "the brake slows the car");
    input.pad.brake = 0;
    input.pad.accelerate = 200;
    input.pad.steerLeftRight = -128; // left on the pad turns the car left
    for (int i = 0; i < 40; ++i) {
        input.timeInMilliseconds += 20;
        physics.ProcessFrame(car, input);
    }
    Check(car.steerAngle > 0.0f, "steering left gives a positive steer angle");
    Check(car.turnSpeed.z > 0.0f, "the car yaws left");
    // Drive into the wall.
    auto wall = sa::MakeAutomobile(TestModel(), h, {0.0f, 110.0f, 0.9f}, 0.0f);
    wall.moveSpeed = {0.0f, 0.5f, 0.0f};
    sa::VehicleFrameInput straight;
    bool hit = false;
    for (int i = 0; i < 80; ++i) {
        straight.timeInMilliseconds += 20;
        physics.ProcessFrame(wall, straight);
        hit = hit || wall.HasHitWall();
    }
    Check(hit, "the car hits the wall");
    Check(wall.matrix.position.y < 121.0f, "the wall stops the car");
    Check(wall.damageIntensity > 0.0f || wall.lastCollisionTime != 0, "the impact is recorded");
    QuadBehaviour(h);
}

// ProcessFrame stage by stage, printing the state after each (SA_VEHICLE_TRACE=scene:frame, the
// same as the oracle's --trace).
void TracedFrame(sa::VehiclePhysicsWorld& physics, sa::VehiclePhysicsState& car, const sa::VehicleFrameInput& input) {
    const auto safe = [&] { return (car.entityFlags & sa::VehicleEntityFlag::kIsInSafePosition) != 0; };
    const auto print = [&](const char* label) {
        std::cerr << label << ": " << Serialise(car) << '\n';
        for (int i = 0; i < 8; ++i) {
            const auto& p = physics.colPoints[static_cast<std::size_t>(i)];
            std::cerr << "   cp " << Hex(p.point.x) << ' ' << Hex(p.point.y) << ' ' << Hex(p.point.z) << ' '
                      << Hex(p.normal.x) << ' ' << Hex(p.normal.y) << ' ' << Hex(p.normal.z) << ' ' << Hex(p.depth)
                      << ' ' << int{p.surfaceA} << ' ' << int{p.pieceA} << ' ' << int{p.lightingA} << ' '
                      << int{p.surfaceB} << ' ' << int{p.pieceB} << ' ' << int{p.lightingB} << '\n';
        }
    };
    physics.ProcessControl(car, input);
    print("control");
    physics.noMoreCollisionTorque = false;
    if (!safe()) {
        physics.ProcessCollision(car);
        print("collision");
    }
    physics.noMoreCollisionTorque = true;
    for (int i = 0; i < 4; ++i) {
        if (!safe()) {
            physics.ProcessCollision(car);
            print("collision");
        }
    }
    if (!safe()) {
        car.entityFlags |= sa::VehicleEntityFlag::kIsStuck;
        physics.ProcessCollision(car);
        print("stuck collision");
        if (!safe()) {
            car.entityFlags |= sa::VehicleEntityFlag::kIsStuck;
        }
    }
    physics.secondShift = false;
    if (!safe()) {
        physics.ProcessShift(car);
        print("shift");
        if (!safe()) {
            car.entityFlags |= sa::VehicleEntityFlag::kIsStuck;
        }
    }
    physics.secondShift = true;
    if (!safe()) {
        physics.ProcessShift(car);
        print("second shift");
        if (!safe()) {
            car.entityFlags |= sa::VehicleEntityFlag::kIsStuck;
            std::cerr << "(stuck damping not traced)\n";
        }
    }
    physics.PreRender(car);
    print("prerender");
}

int Compare(const char* fixturePath, const std::filesystem::path& content) {
    sa::SurfaceInfos surfaces;
    std::string error;
    if (!surfaces.LoadAdhesiveLimits(Read(content / "data" / "surface.dat"), &error) ||
        !surfaces.LoadSurfaceInfos(Read(content / "data" / "surfinfo.dat"), &error)) {
        std::cerr << "surfaces: " << error << '\n';
        return 1;
    }
    sa::HandlingDataMgr handlingData;
    if (!handlingData.LoadHandlingData(Read(content / "data" / "handling.cfg"), &error)) {
        std::cerr << "handling: " << error << '\n';
        return 1;
    }
    static_assert(sizeof(sa::VehicleHandling) == 224 && std::is_trivially_copyable_v<sa::VehicleHandling>);
    std::ifstream fixture(fixturePath);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    std::map<std::string, std::vector<sa::ColFileEntry>> files;
    std::unique_ptr<sa::CollisionWorld> world;
    std::unique_ptr<sa::VehiclePhysicsWorld> physics;
    sa::VehiclePhysicsState car;
    sa::VehicleModelSetup model;
    sa::VehicleHandling handling{};
    float drivingSkill = 1.0f;
    bool perfectHandling = false, allCarsHaveNitro = false, carsFly = false;
    sa::FlyingHandling flying{};
    // The quad scenes: the bike row CQuadBike's constructor takes (a "quad" line).
    bool quad = false;
    sa::BikeHandling bike{};
    int quadScenes = 0;
    int cheatPeriod = 0;
    bool sceneFailed = false;
    int scenes = 0, frames = 0, failedScenes = 0, sceneFrame = 0, touching = 0, walls = 0, airborne = 0;
    // The water scenes of tools/prepare_car_water_oracle.py: a "water" line after "scene", a
    // "wet" line after each step with what the car asked of its driver and of the effects.
    std::unique_ptr<sa::WaterLevel> water;
    sa::WaterWaveInputs waves;
    int submerged = 0, splashes = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "scene") {
            int index = 0, handlingIndex = 0;
            std::string name, mode;
            in >> index >> name >> handlingIndex >> mode;
            drivingSkill = F(in);
            world = std::make_unique<sa::CollisionWorld>();
            physics = std::make_unique<sa::VehiclePhysicsWorld>(*world, surfaces);
            sceneFailed = false;
            sceneFrame = 0;
            perfectHandling = allCarsHaveNitro = carsFly = false;
            flying = {};
            quad = false;
            cheatPeriod = 0;
            waves = {};
            ++scenes;
        } else if (kind == "water") {
            if (!water) {
                water = std::make_unique<sa::WaterLevel>();
                if (!water->ReadWaterLevels(Read(content / "data" / "water.dat"), &error)) {
                    std::cerr << "water: " << error << '\n';
                    return 1;
                }
            }
            waves.wavyness = F(in);
            in >> waves.waterTimeOffset;
            physics->water = water.get();
        } else if (kind == "cheats") {
            int perfect = 0, nitro = 0, fly = 0;
            in >> perfect >> nitro >> cheatPeriod >> fly;
            perfectHandling = perfect != 0;
            allCarsHaveNitro = nitro != 0;
            carsFly = fly != 0;
        } else if (kind == "quad") {
            static_assert(sizeof(sa::BikeHandling) == 0x40 && std::is_trivially_copyable_v<sa::BikeHandling>);
            std::array<std::uint32_t, 16> words{};
            for (auto& w : words) {
                std::string token;
                in >> token;
                w = static_cast<std::uint32_t>(std::stoul(token, nullptr, 16));
            }
            std::memcpy(&bike, words.data(), sizeof bike);
            const auto* loaded = handlingData.GetBikeHandlingPointer(static_cast<unsigned>(handling.vehicleId));
            if (!loaded || std::memcmp(loaded, &bike, sizeof bike) != 0) {
                std::cerr << "scene " << scenes - 1 << ": HandlingDataMgr's bike line differs from the exe's\n";
                return 1;
            }
            quad = true;
            ++quadScenes;
        } else if (kind == "flying") {
            // m_pFlyingHandlingData of CAutomobile's constructor (CarsFly scenes).
            static_assert(sizeof(sa::FlyingHandling) == 0x58 && std::is_trivially_copyable_v<sa::FlyingHandling>);
            std::array<std::uint32_t, 22> words{};
            for (auto& w : words) {
                std::string token;
                in >> token;
                w = static_cast<std::uint32_t>(std::stoul(token, nullptr, 16));
            }
            std::memcpy(&flying, words.data(), sizeof flying);
            const auto* loaded = handlingData.GetFlyingPointer(static_cast<std::uint8_t>(handling.vehicleId));
            if (!loaded || std::memcmp(loaded, &flying, sizeof flying) != 0) {
                std::cerr << "scene " << scenes - 1 << ": HandlingDataMgr's flying line differs from the exe's\n";
                return 1;
            }
        } else if (kind == "vehicle") {
            model = {};
            in >> model.modelId;
            model.wheelSizeFront = F(in);
            model.wheelSizeRear = F(in);
            for (auto& w : model.wheelPositions) {
                w = V(in);
            }
            auto& col = model.collision;
            col.boxMin = V(in);
            col.boxMax = V(in);
            col.sphereCentre = V(in);
            col.sphereRadius = F(in);
            std::size_t count = 0;
            in >> count;
            col.spheres.resize(count);
            for (auto& s : col.spheres) {
                s.centre = V(in);
                s.radius = F(in);
                int m = 0, p = 0, b = 0, l = 0;
                in >> m >> p >> b >> l;
                s.surface = {static_cast<std::uint8_t>(m), static_cast<std::uint8_t>(p), static_cast<std::uint8_t>(b),
                             static_cast<std::uint8_t>(l)};
            }
            in >> count;
            col.vertices.resize(count);
            for (auto& v : col.vertices) {
                in >> v.x >> v.y >> v.z;
            }
            in >> count;
            col.triangles.resize(count);
            for (auto& t : col.triangles) {
                int m = 0, l = 0;
                in >> t.a >> t.b >> t.c >> m >> l;
                t.material = static_cast<std::uint8_t>(m);
                t.light = static_cast<std::uint8_t>(l);
            }
        } else if (kind == "handling") {
            std::array<std::uint32_t, 56> words{};
            for (auto& w : words) {
                std::string token;
                in >> token;
                w = static_cast<std::uint32_t>(std::stoul(token, nullptr, 16));
            }
            std::memcpy(&handling, words.data(), sizeof handling);
            const auto* loaded = handlingData.GetVehiclePointer(static_cast<unsigned>(handling.vehicleId));
            if (!loaded || std::memcmp(loaded, &handling, 0x90) != 0 ||
                std::memcmp(reinterpret_cast<const char*>(loaded) + 0x94, reinterpret_cast<const char*>(&handling) + 0x94,
                            224 - 0x94) != 0) {
                std::cerr << "scene " << scenes - 1 << ": HandlingDataMgr differs from the exe's handling\n";
                return 1;
            }
        } else if (kind == "building") {
            std::string file, name;
            int uses = 1;
            in >> file >> name >> uses;
            auto& entries = files[file];
            if (entries.empty() && !sa::LoadCollisionFile(
                    [&] { const auto t = Read(content / "collision" / file); return std::vector<std::uint8_t>(t.begin(), t.end()); }(),
                    entries, &error)) {
                std::cerr << file << ": " << error << '\n';
                return 1;
            }
            const sa::ColModel* found = nullptr;
            for (const auto& entry : entries) {
                if (entry.name == name) {
                    found = &entry.model;
                    break;
                }
            }
            if (!found) {
                std::cerr << "missing model " << file << ' ' << name << '\n';
                return 1;
            }
            sa::Matrix m;
            m.right = V(in);
            m.forward = V(in);
            m.up = V(in);
            m.position = V(in);
            world->AddBuilding({world->AddModel(*found), m, uses != 0});
        } else if (kind == "car") {
            const sa::Vector3 position = V(in);
            const float heading = F(in);
            car = sa::MakeAutomobile(model, handling, position, heading);
            car.plane.handling = flying;
            if (quad) {
                sa::MakeQuadBike(car, bike);
            }
            car.moveSpeed = V(in);
        } else if (kind == "setup") {
            // The oracle's matrix comes from Python's cos and sin: take its rotation as given.
            car.matrix.right = V(in);
            car.matrix.forward = V(in);
            car.matrix.up = V(in);
            const std::string expected = line.substr(6);
            const auto actual = Serialise(car);
            if (actual != expected) {
                std::cerr << "scene " << scenes - 1 << " set-up: " << FirstDifference(actual, expected) << '\n';
                sceneFailed = true;
                ++failedScenes;
            }
        } else if (kind == "lines") {
            std::ostringstream out;
            const auto& col = car.collision;
            const auto v3 = [&](const sa::Vector3& v) { out << Hex(v.x) << ' ' << Hex(v.y) << ' ' << Hex(v.z) << ' '; };
            v3(col.boxMin);
            v3(col.boxMax);
            v3(col.sphereCentre);
            out << Hex(col.sphereRadius) << ' ';
            for (const auto& l : col.lines) {
                v3(l.start);
                v3(l.end);
            }
            for (const auto& s : col.spheres) {
                v3(s.centre);
                out << Hex(s.radius) << ' ';
            }
            std::string actual = out.str();
            actual.pop_back();
            std::string expected = line.substr(6);
            if (actual != expected) {
                std::cerr << "scene " << scenes - 1 << " suspension lines: " << FirstDifference(actual, expected)
                          << '\n';
                sceneFailed = true;
                ++failedScenes;
            }
        } else if (kind == "step") {
            if (sceneFailed) {
                continue;
            }
            sa::VehicleFrameInput input;
            input.timeStep = F(in);
            int lr = 0, ud = 0, accelerate = 0, brake = 0, handbrake = 0;
            in >> input.timeInMilliseconds >> lr >> ud >> accelerate >> brake >> handbrake;
            input.pad = {static_cast<std::int16_t>(lr), static_cast<std::int16_t>(ud),
                         static_cast<std::int16_t>(accelerate), static_cast<std::int16_t>(brake), handbrake != 0};
            input.frameCounter = static_cast<std::uint32_t>(sceneFrame);
            input.drivingSkill = drivingSkill;
            input.perfectHandling = perfectHandling;
            input.allCarsHaveNitro = allCarsHaveNitro;
            input.carsFly = carsFly;
            if (cheatPeriod > 0 && sceneFrame % cheatPeriod == cheatPeriod - 1) {
                input.pad.hornJustDown = true;
                input.pad.carGunFired = 1;
            }
            std::string equals;
            in >> equals;
            if (equals == "g") {
                int gunUpDown = 0;
                in >> gunUpDown >> equals;
                input.pad.carGunUpDown = static_cast<std::int16_t>(gunUpDown);
            }
            std::string expected;
            std::getline(in, expected);
            expected.erase(0, expected.find_first_not_of(' '));
            physics->waves = waves;
            physics->waves.timeInMilliseconds = input.timeInMilliseconds;
            physics->waterSplashes.clear();
            physics->waterSplashReports = 0;
            const char* trace = std::getenv("SA_VEHICLE_TRACE");
            if (trace && std::to_string(scenes - 1) + ":" + std::to_string(sceneFrame) == trace) {
                TracedFrame(*physics, car, input);
            } else {
                physics->ProcessFrame(car, input);
            }
            ++sceneFrame;
            ++frames;
            touching += car.numContactWheels > 0;
            airborne += car.numContactWheels == 0;
            walls += car.HasHitWall();
            submerged += (car.physicalFlags & sa::VehiclePhysicalFlag::kSubmergedInWater) != 0;
            const auto actual = Serialise(car);
            if (actual == expected && physics->water) {
                // The driver is the player (CPed::IsPlayer); the oracle records the calls.
                std::string wet;
                if (!std::getline(fixture, wet) || wet.rfind("wet ", 0) != 0) {
                    std::cerr << "scene " << scenes - 1 << ": wet line missing\n";
                    return 1;
                }
                const auto action = sa::VehicleWaterOccupant(car.water, true, car.water.WaterTight(car.autoFlags));
                const bool breath = action == sa::VehicleWaterOccupantAction::Breath ||
                                    action == sa::VehicleWaterOccupantAction::KnockOffAndBreath;
                std::ostringstream port;
                port << "wet " << (breath ? "1 1 3f800000" : "0") << ' ' << (car.water.resetBreath ? 1 : 0) << ' '
                     << physics->waterSplashReports << ' ' << physics->waterSplashes.size();
                for (const auto& p : physics->waterSplashes) {
                    port << ' ' << Hex(p.position.x) << ' ' << Hex(p.position.y) << ' ' << Hex(p.position.z) << ' '
                         << Hex(p.velocity.x) << ' ' << Hex(p.velocity.y) << ' ' << Hex(p.velocity.z);
                }
                splashes += static_cast<int>(physics->waterSplashes.size());
                if (port.str() != wet) {
                    sceneFailed = true;
                    ++failedScenes;
                    if (failedScenes <= 10) {
                        std::cerr << "scene " << scenes - 1 << " frame " << sceneFrame - 1 << " occupants/splash: "
                                  << FirstDifference(port.str(), wet) << '\n';
                        if (std::getenv("SA_VEHICLE_VERBOSE")) {
                            std::cerr << "  port " << port.str() << "\n  exe  " << wet << '\n';
                        }
                    }
                }
                continue;
            }
            if (actual != expected) {
                sceneFailed = true;
                ++failedScenes;
                if (failedScenes <= 10) {
                    std::cerr << "scene " << scenes - 1 << " frame " << sceneFrame - 1 << ": "
                              << FirstDifference(actual, expected) << '\n';
                    if (std::getenv("SA_VEHICLE_VERBOSE")) {
                        std::cerr << "  port " << actual << "\n  exe  " << expected << '\n';
                    }
                }
            }
        }
    }
    std::cout << scenes << " scenes, " << frames << " frames compared (" << touching << " on wheels, " << airborne
              << " in the air, " << walls << " against walls, " << submerged << " submerged, " << splashes << " splash particles, " << quadScenes << " quad scenes), " << failedScenes << " scenes differ\n";
    return failedScenes == 0 && scenes > 0 ? 0 : 1;
}

}

int main(int argc, char** argv) {
    if (argc == 3) {
        return Compare(argv[1], argv[2]);
    }
    Behaviour();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "vehicle physics behaviour ok\n";
    return 0;
}
