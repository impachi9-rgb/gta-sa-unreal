#include "PlanePhysics.h"
#include "VehiclePhysics.h"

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

// Behaviour checks of the other vehicle classes (VehicleKind) on synthetic water, and with a
// fixture from tools/prepare_boat_oracle.py a frame-by-frame comparison of boats with gta_sa.exe
// 1.0 US run in Unicorn. Arguments for the comparison: fixture file, converted content folder.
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

// The state line of tools/prepare_boat_oracle.py (BoatOracle.boat_state).
std::string Serialise(const sa::VehiclePhysicsState& c, const sa::VehiclePhysicsWorld& w) {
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
    out << Hex(c.steerAngle) << ' ' << Hex(c.secondSteerAngle) << ' ' << Hex(c.gasPedal) << ' ' << Hex(c.brakePedal)
        << ' ' << Hex(c.rawSteerAngle) << ' ' << Hex(c.health) << ' ' << Hex(c.buoyancyConstant) << ' ';
    out << Hex(c.boat.engineSpeed) << ' ' << int{c.boat.flags} << ' ' << Hex(c.boat.lockedHeading) << ' ';
    v3(c.boat.buoyancyForce);
    out << Hex(c.boat.prevVolume) << ' ';
    out << int{c.numEntitiesCollided};
    for (const auto e : c.collidedEntities) out << ' ' << e;
    out << ' ' << c.lastCollisionTime << ' ' << Hex(c.damageIntensity) << ' ' << c.damageEntity << ' '
        << c.pieceType << ' ';
    v3(c.lastCollisionImpactVelocity);
    v3(c.lastCollisionPosn);
    out << Hex(c.movingSpeed) << ' ' << int{c.contactSurface} << ' ';
    out << Hex(w.buoyancyWaterLevel) << ' ' << Hex(w.buoyancyImmersion);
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

// A boat of 4 x 10 x 2 m: the hull as spheres, on flat water at z = 0 from -500 to 500.
sa::VehicleModelSetup TestBoatModel() {
    sa::VehicleModelSetup model;
    model.modelId = 473;
    auto& col = model.collision;
    col.boxMin = {-1.4f, -2.2f, -0.35f};
    col.boxMax = {1.45f, 2.7f, 1.1f};
    col.sphereCentre = {0.0f, 0.25f, 0.4f};
    col.sphereRadius = 3.0f;
    for (float y = -1.8f; y <= 2.3f; y += 0.8f) {
        col.spheres.push_back({{0.0f, y, 0.1f}, 0.5f, {63, 0, 0, 0}});
    }
    return model;
}

sa::VehicleHandling TestBoatHandling() {
    sa::VehicleHandling h{};
    h.mass = 800.0f;
    h.turnMass = 3000.0f;
    h.dragMultiplier = 20.0f;
    h.centreOfMass = {0.0f, 0.0f, -0.2f};
    h.buoyancyConstant = 4.0f * 800.0f * 0.008f; // four times its weight when fully under water
    h.tractionMultiplier = 0.9f;
    h.transmission.engineAcceleration = 1.0f;
    h.brakeDeceleration = 0.8f;
    h.brakeBias = 0.5f;
    h.steeringLock = 30.0f;
    h.tractionLoss = 1.0f;
    h.tractionBias = 0.5f;
    h.suspensionForceLevel = 1.0f;
    h.suspensionDampingLevel = 0.5f;
    h.suspensionLowerLimit = 0.4f;
    return h;
}

sa::BoatHandling TestBoat() {
    sa::BoatHandling b{};
    b.thrustY = 0.6f;
    b.thrustZ = 0.8f;
    b.thrustApplicationZ = 0.5f;
    b.aquaplaneForce = 1.0f;
    b.aquaplaneLimit = 3.0f;
    b.aquaplaneOffset = 0.3f;
    b.waveAudioMultiplier = 1.0f;
    b.moveResistance = {0.99f, 0.99f, 0.9f};
    b.turnResistance = {0.98f, 0.98f, 0.98f};
    return b;
}

void Behaviour() {
    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    sa::VehiclePhysicsWorld physics(world, surfaces);
    sa::WaterLevel water;
    Check(water.AddWaterLevelQuad({sa::WaterVertexInput{-500, -500, {}}, {500, -500, {}}, {-500, 500, {}},
                                   {500, 500, {}}}, 0) &&
              water.FillQuadsAndTrianglesList(),
          "the test water builds");
    physics.water = &water;
    sa::VehiclePhysicsState boat =
        sa::MakeBoat(TestBoatModel(), TestBoatHandling(), TestBoat(), {0.0f, 0.0f, 1.0f}, 0.0f);
    Check(boat.kind == sa::VehicleKind::Boat && boat.collision.lines.empty(), "a boat has no suspension lines");
    sa::VehicleFrameInput input;
    std::uint32_t time = 1000;
    const auto run = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            time += 20;
            input.timeInMilliseconds = time;
            physics.ProcessFrame(boat, input);
        }
    };
    // Dropped 1 m above the water it settles on it.
    run(300);
    Check(boat.matrix.position.z > -1.0f && boat.matrix.position.z < 0.8f,
          "the boat floats (z " + std::to_string(boat.matrix.position.z) + ")");
    Check(std::fabs(boat.moveSpeed.z) < 0.01f, "the boat comes to rest on the water");
    Check((boat.boat.flags & 1) != 0 && (boat.physicalFlags & sa::VehiclePhysicalFlag::kSubmergedInWater) != 0,
          "the boat is in the water");
    // Full throttle drives it forward (+y).
    input.pad.accelerate = 255;
    run(150);
    Check(boat.moveSpeed.y > 0.1f, "throttle drives the boat forward (" + std::to_string(boat.moveSpeed.y) + ")");
    Check(boat.gasPedal == 1.0f && boat.boat.engineSpeed > 0.2f, "the propeller spins up");
    // Steering left turns it left (heading grows).
    const float before = std::atan2(-boat.matrix.forward.x, boat.matrix.forward.y);
    input.pad.steerLeftRight = -128;
    run(60);
    const float after = std::atan2(-boat.matrix.forward.x, boat.matrix.forward.y);
    Check(std::fabs(after - before) > 0.1f, "steering turns the boat");
    Check(boat.steerAngle > 0.0f, "the rudder angle follows the pad");
    // Out of the water (beyond the quad) the boat falls.
    sa::VehiclePhysicsState dry = sa::MakeBoat(TestBoatModel(), TestBoatHandling(), TestBoat(), {900.0f, 0.0f, 5.0f}, 0.0f);
    input = {};
    for (int i = 0; i < 20; ++i) {
        physics.ProcessFrame(dry, input);
    }
    Check(dry.moveSpeed.z < -0.1f && (dry.boat.flags & 1) == 0, "out of the water a boat falls");
}

// The flying cheats (docs/notes/cheats.ru.md, rows 35 and 48): FlyingControl's pad controls,
// BoatsFly after CBoat's ProcessBoatControl (0x6F1FBA) and the gates of
// CAutomobile::ProcessFlyingCarStuff (0x6A8500). The car's flight itself is compared with the
// executable in vehicle_physics_executable_comparison.
void FlyingCheats() {
    sa::PlaneFlyingInputs controls;
    sa::PlaneFlyingControlsFromPad(controls, nullptr);
    Check(controls.lateral == 0.0f && controls.pitch == 0.0f && controls.throttle == 0.0f && controls.rollFromLateral,
          "without a driver's pad the markers read 0");
    sa::VehiclePadInput pad;
    pad.steerLeftRight = -128;
    pad.steerUpDown = 64;
    pad.accelerate = 255;
    pad.brake = 51;
    pad.carGunUpDown = 1;
    sa::PlaneFlyingControlsFromPad(controls, &pad);
    Check(controls.lateral == -1.0f && controls.pitch == 0.5f && controls.throttle == 204.0f * 0.003921568859368563f,
          "the pad gives the steering, the pitch and (accelerate - brake) / 255");
    pad.carGunUpDown = -2;
    sa::PlaneFlyingControlsFromPad(controls, &pad);
    Check(controls.pitch == 2.0f * 0.0078125f, "the car gun's up/down above 1 replaces the pitch, negated");

    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    sa::VehiclePhysicsWorld physics(world, surfaces);
    sa::WaterLevel water;
    Check(water.AddWaterLevelQuad({sa::WaterVertexInput{-500, -500, {}}, {500, -500, {}}, {-500, 500, {}},
                                   {500, 500, {}}}, 0) &&
              water.FillQuadsAndTrianglesList(),
          "the test water builds");
    physics.water = &water;
    sa::FlyingHandling flying{};
    flying.thrust = 0.6f;
    flying.thrustFallOff = 0.5f;
    flying.formLift = 0.1f;
    flying.attackLift = 1.0f;
    flying.pitch = 0.0f;
    flying.turnResistance = {0.9f, 0.9f, 0.9f};
    const auto fly = [&](std::int32_t modelId, bool cheat) {
        sa::VehiclePhysicsState boat =
            sa::MakeBoat(TestBoatModel(), TestBoatHandling(), TestBoat(), {0.0f, 0.0f, 0.5f}, 0.0f);
        boat.modelId = modelId;
        boat.plane.handling = flying;
        sa::VehicleFrameInput input;
        input.boatsFly = cheat;
        input.pad.accelerate = 255;
        std::uint32_t time = 1000;
        for (int i = 0; i < 20; ++i) {
            time += 20;
            input.timeInMilliseconds = time;
            physics.ProcessFrame(boat, input);
        }
        return boat;
    };
    const sa::VehiclePhysicsState plain = fly(453, false), flown = fly(453, true);
    // The test boat's full throttle alone makes it leap later; 20 frames keep it on the water.
    Check(flown.matrix.position.z > 2.0f && plain.matrix.position.z < 1.5f,
          "BoatsFly lifts a boat off the water (z " + std::to_string(flown.matrix.position.z) + " against " +
              std::to_string(plain.matrix.position.z) + ")");
    const sa::VehiclePhysicsState skimmer = fly(460, true), skimmerPlain = fly(460, false);
    Check(std::memcmp(&skimmer.matrix, &skimmerPlain.matrix, sizeof skimmer.matrix) == 0 &&
              std::memcmp(&skimmer.moveSpeed, &skimmerPlain.moveSpeed, sizeof skimmer.moveSpeed) == 0,
          "the Skimmer does not take the BoatsFly branch");

    // CAutomobile::ProcessFlyingCarStuff's gates: status 0, 3 or 8, the flag, a moving car.
    sa::VehiclePhysicsState car;
    car.plane.handling = flying;
    car.moveSpeed = {0.0f, 0.5f, 0.0f};
    sa::VehicleFrameInput input;
    input.carsFly = true;
    const auto changed = [&](std::uint8_t status, bool flag, sa::Vector3 speed) {
        sa::VehiclePhysicsState c = car;
        c.status = status;
        c.moveSpeed = speed;
        input.carsFly = flag;
        sa::AutomobileFlyingCarStuff(c, input);
        return std::memcmp(&c.moveSpeed, &speed, sizeof speed) != 0;
    };
    Check(changed(0, true, car.moveSpeed) && changed(3, true, car.moveSpeed) && changed(8, true, car.moveSpeed),
          "a player, physics or remote controlled car flies");
    Check(!changed(4, true, car.moveSpeed) && !changed(2, true, car.moveSpeed) && !changed(0, false, car.moveSpeed),
          "an abandoned or simple car, or no cheat, does not");
    Check(!changed(0, true, {0.0f, 0.0f, 0.0f}), "a car standing still does not fly");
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
    sa::WaterLevel water;
    if (!water.ReadWaterLevels(Read(content / "data" / "water.dat"), &error)) {
        std::cerr << "water: " << error << '\n';
        return 1;
    }
    std::ifstream fixture(fixturePath);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    std::map<std::string, std::vector<sa::ColFileEntry>> files;
    std::unique_ptr<sa::CollisionWorld> world;
    std::unique_ptr<sa::VehiclePhysicsWorld> physics;
    sa::VehiclePhysicsState boat;
    sa::VehicleModelSetup model;
    sa::VehicleHandling handling{};
    bool sceneFailed = false;
    int scenes = 0, frames = 0, failedScenes = 0, sceneFrame = 0, inWater = 0, walls = 0, contactScenes = 0;
    sa::WaterWaveInputs waves;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "scene") {
            int index = 0, handlingIndex = 0;
            std::string name, mode;
            in >> index >> name >> handlingIndex >> mode;
            waves = {};
            waves.wavyness = F(in);
            in >> waves.waterTimeOffset;
            world = std::make_unique<sa::CollisionWorld>();
            physics = std::make_unique<sa::VehiclePhysicsWorld>(*world, surfaces);
            physics->water = &water;
            sceneFailed = false;
            sceneFrame = 0;
            ++scenes;
        } else if (kind == "vehicle") {
            model = {};
            in >> model.modelId;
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
        } else if (kind == "boat") {
            const sa::Vector3 position = V(in);
            const float heading = F(in);
            std::array<std::uint32_t, 15> words{};
            for (auto& w : words) {
                std::string token;
                in >> token;
                w = static_cast<std::uint32_t>(std::stoul(token, nullptr, 16));
            }
            sa::BoatHandling boatHandling{};
            static_assert(sizeof(sa::BoatHandling) == 60 && std::is_trivially_copyable_v<sa::BoatHandling>);
            std::memcpy(&boatHandling, words.data(), sizeof boatHandling);
            const auto* loaded = handlingData.GetBoatPointer(static_cast<std::uint8_t>(handling.vehicleId));
            if (!loaded || std::memcmp(loaded, &boatHandling, sizeof boatHandling) != 0) {
                std::cerr << "scene " << scenes - 1 << ": HandlingDataMgr's boat data differs from the exe's\n";
                return 1;
            }
            boat = sa::MakeBoat(model, handling, boatHandling, position, heading);
        } else if (kind == "setup") {
            boat.matrix.right = V(in);
            boat.matrix.forward = V(in);
            boat.matrix.up = V(in);
            const std::string expected = line.substr(6);
            const auto actual = Serialise(boat, *physics);
            if (actual != expected) {
                std::cerr << "scene " << scenes - 1 << " set-up: " << FirstDifference(actual, expected) << '\n';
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
            physics->waves.timeInMilliseconds = input.timeInMilliseconds;
            physics->waves.waterTimeOffset = waves.waterTimeOffset;
            physics->waves.wavyness = waves.wavyness;
            std::string equals;
            in >> equals;
            std::string expected;
            std::getline(in, expected);
            expected.erase(0, expected.find_first_not_of(' '));
            {
                // The collision response of boats against buildings is not yet exact
                // (docs/notes/vehicles-other.ru.md): a scene is compared up to the first frame
                // in which the exe's boat records a collision.
                std::istringstream tokens(expected);
                std::string token;
                for (int i = 0; i <= 45 && tokens >> token; ++i) {
                }
                if (token != "0") {
                    sceneFailed = true;
                    ++contactScenes;
                    continue;
                }
            }
            const char* trace = std::getenv("SA_VEHICLE_TRACE");
            if (trace && std::to_string(scenes - 1) + ":" + std::to_string(sceneFrame) == trace) {
                // The stages of ProcessFrame up to the first collision passes.
                physics->ProcessControl(boat, input);
                std::cout << "control: " << Serialise(boat, *physics) << std::endl;
                physics->noMoreCollisionTorque = false;
                for (int i = 0; i < 5 && (boat.entityFlags & sa::VehicleEntityFlag::kIsInSafePosition) == 0; ++i) {
                    physics->ProcessCollision(boat);
                    physics->noMoreCollisionTorque = true;
                    std::cout << "collision: " << Serialise(boat, *physics) << std::endl;
                }
            } else {
                physics->ProcessFrame(boat, input);
            }
            ++sceneFrame;
            ++frames;
            inWater += (boat.boat.flags & 1) != 0;
            walls += boat.HasHitWall();
            const auto actual = Serialise(boat, *physics);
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
    std::cout << scenes << " scenes, " << frames << " frames compared (" << inWater << " in the water), " << contactScenes
              << " scenes stopped at their first collision (" << walls
              << " frames against walls before it), " << failedScenes << " scenes differ\n";
    return failedScenes == 0 && scenes > 0 ? 0 : 1;
}

}

int main(int argc, char** argv) {
    if (argc == 3) {
        return Compare(argv[1], argv[2]);
    }
    Behaviour();
    FlyingCheats();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "other vehicles behaviour ok\n";
    return 0;
}
