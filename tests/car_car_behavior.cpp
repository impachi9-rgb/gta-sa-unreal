#include "PedPhysics.h"
#include "VehicleModel.h"
#include "VehiclePhysics.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// Automobiles against each other (VehiclePhysicsVehicles.cpp): behaviour checks on two synthetic
// cars, and with a fixture from tools/prepare_car_car_oracle.py a frame-by-frame comparison with
// gta_sa.exe 1.0 US run in Unicorn: two real CAutomobiles on the player's own map running the
// collision passes of CWorld::Process against each other. Arguments for the comparison: fixture
// file, converted content folder.
// The debugging hook of the core (ObjectPhysicsInternal.h): called at the entry of the CPhysical
// routines with `this` and its speeds.
namespace sa::objphys {
extern void (*gTrace)(const char* what, std::int32_t self, const sa::Vector3& move, const sa::Vector3& turn,
                      std::uint32_t entityFlags);
}

namespace {

int failures = 0;

void Check(bool ok, const std::string& message) {
    if (!ok && failures++ < 40) {
        std::cerr << "FAIL: " << message << '\n';
    }
}

std::string Hex(float v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", std::bit_cast<std::uint32_t>(v));
    return text;
}

std::string Dword(std::uint32_t v) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", v);
    return text;
}

float F(std::istream& in) {
    std::string token;
    in >> token;
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(token, nullptr, 16)));
}

std::uint32_t U(std::istream& in) {
    std::string token;
    in >> token;
    return static_cast<std::uint32_t>(std::stoul(token, nullptr, 16));
}

sa::Vector3 V(std::istream& in) {
    const float x = F(in), y = F(in), z = F(in);
    return {x, y, z};
}

std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

std::string FirstDifference(const std::string& a, const std::string& b) {
    std::istringstream sa_(a), sb(b);
    std::string ta, tb;
    for (int i = 0; sa_ >> ta && sb >> tb; ++i) {
        if (ta != tb) {
            return "field " + std::to_string(i) + " port " + ta + " exe " + tb;
        }
    }
    return "length";
}

sa::Matrix ReadMatrix(std::istream& in) {
    sa::Matrix m;
    m.right = V(in);
    m.forward = V(in);
    m.up = V(in);
    m.position = V(in);
    return m;
}

// The order of CarCarOracle.full_state.
std::string Serialise(const sa::VehiclePhysicsState& v) {
    std::ostringstream out;
    const auto v3 = [&](const sa::Vector3& a) { out << Hex(a.x) << ' ' << Hex(a.y) << ' ' << Hex(a.z) << ' '; };
    v3(v.matrix.right);
    v3(v.matrix.forward);
    v3(v.matrix.up);
    v3(v.matrix.position);
    v3(v.moveSpeed);
    v3(v.turnSpeed);
    v3(v.frictionMoveSpeed);
    v3(v.frictionTurnSpeed);
    out << Dword(v.entityFlags) << ' ' << Dword(v.physicalFlags) << ' ' << int{v.status} << ' '
        << Dword(v.vehicleFlags) << ' ' << v.lastCollisionTime << ' ' << int{v.numEntitiesCollided};
    for (const auto e : v.collidedEntities) {
        out << ' ' << e;
    }
    out << ' ' << Hex(v.damageIntensity) << ' ' << v.damageEntity << ' ' << v.pieceType << ' ';
    v3(v.lastCollisionImpactVelocity);
    v3(v.lastCollisionPosn);
    for (const float f : v.wheelsSuspensionCompression) {
        out << Hex(f) << ' ';
    }
    for (const auto l : v.collisionLighting) {
        out << int{l} << ' ';
    }
    out << int{v.contactSurface} << ' ' << v.alarmState;
    return out.str();
}

int Compare(const char* fixturePath, const std::filesystem::path& content) {
    sa::SurfaceInfos surfaces;
    sa::HandlingDataMgr handlingData;
    std::string error;
    if (!surfaces.LoadAdhesiveLimits(Read(content / "data" / "surface.dat"), &error) ||
        !surfaces.LoadSurfaceInfos(Read(content / "data" / "surfinfo.dat"), &error) ||
        !handlingData.LoadHandlingData(Read(content / "data" / "handling.cfg"), &error)) {
        std::cerr << "data: " << error << '\n';
        return 1;
    }
    std::ifstream fixture(fixturePath);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    std::map<std::string, std::vector<sa::ColFileEntry>> files;
    std::unique_ptr<sa::CollisionWorld> world;
    std::unique_ptr<sa::PedPhysicsWorld> physics;
    std::unique_ptr<sa::VehiclePhysicsWorld> vehicles;
    std::vector<std::unique_ptr<sa::VehiclePhysicsState>> cars;
    sa::VehicleModelSetup model;
    sa::VehicleHandling handling{};
    bool sceneFailed = false;
    int scenes = 0, frames = 0, failedScenes = 0, sceneFrame = 0, touching = 0, impacts = 0;
    std::uint32_t unported = 0;
    std::string line, sceneKind;
    const char* traceAt = std::getenv("SA_CAR_CAR_TRACE");
    const auto fail = [&](const std::string& message) {
        sceneFailed = true;
        ++failedScenes;
        if (failedScenes <= 10) {
            std::cerr << "scene " << scenes - 1 << " (" << sceneKind << ") frame " << sceneFrame << ": " << message
                      << '\n';
        }
    };
    const auto states = [&] {
        std::string text;
        for (const auto& car : cars) {
            text += (text.empty() ? "" : " ; ") + Serialise(*car);
        }
        return text;
    };
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "scene") {
            int index = 0;
            in >> index >> sceneKind;
            if (vehicles) {
                unported += vehicles->unportedPaths + physics->unportedResponses;
            }
            world = std::make_unique<sa::CollisionWorld>();
            physics = std::make_unique<sa::PedPhysicsWorld>(*world, surfaces);
            vehicles = std::make_unique<sa::VehiclePhysicsWorld>(*world, surfaces);
            vehicles->objects = physics.get();
            cars.clear();
            vehicles->vehicleAt = [&cars](std::int32_t entity) -> sa::VehiclePhysicsState* {
                for (const auto& car : cars) {
                    if (car->worldEntity == entity) {
                        return car.get();
                    }
                }
                return nullptr;
            };
            sceneFailed = false;
            sceneFrame = 0;
            ++scenes;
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
            if (entries.empty()) {
                const auto text = Read(content / "collision" / file);
                if (!sa::LoadCollisionFile(std::vector<std::uint8_t>(text.begin(), text.end()), entries, &error)) {
                    std::cerr << file << ": " << error << '\n';
                    return 1;
                }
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
            world->AddBuilding({world->AddModel(*found), ReadMatrix(in), uses != 0});
        } else if (kind == "car") {
            const sa::Matrix m = ReadMatrix(in);
            int status = 0, modelId = 0, alarm = 0;
            in >> status;
            const std::uint32_t eflags = U(in), pflags = U(in);
            const float mass = F(in), turnMass = F(in), elasticity = F(in);
            const sa::Vector3 com = V(in);
            const float brightness = F(in);
            const sa::Vector3 move = V(in), turn = V(in);
            in >> modelId >> alarm;
            auto car = std::make_unique<sa::VehiclePhysicsState>(sa::MakeAutomobile(model, handling, m.position, 0.0f));
            car->matrix = m;
            car->status = static_cast<std::uint8_t>(status);
            car->entityFlags = eflags;
            car->contactSurfaceBrightness = brightness;
            car->moveSpeed = move;
            car->turnSpeed = turn;
            car->alarmState = static_cast<std::uint16_t>(alarm);
            if (car->mass != mass || car->turnMass != turnMass || car->elasticity != elasticity ||
                car->centreOfMass.x != com.x || car->centreOfMass.y != com.y || car->centreOfMass.z != com.z) {
                fail("the CPhysical fields of MakeAutomobile differ from the car of the exe");
            }
            car->physicalFlags = pflags;
            car->worldEntity = world->AddVehicle({world->AddModel(car->collision), m, true});
            cars.push_back(std::move(car));
        } else if (kind == "lines") {
            std::ostringstream out;
            const auto& col = cars.back()->collision;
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
            if (actual != line.substr(6)) {
                fail("suspension lines " + FirstDifference(actual, line.substr(6)));
            }
        } else if (kind == "start") {
            if (!sceneFailed && states() != line.substr(6)) {
                fail("start " + FirstDifference(states(), line.substr(6)));
            }
        } else if (kind == "step") {
            if (sceneFailed) {
                continue;
            }
            const float timeStep = F(in);
            std::uint32_t timeMs = 0;
            in >> timeMs;
            const std::string expected = line.substr(line.find(" = ") + 3);
            vehicles->timeStep = timeStep;
            vehicles->timeInMilliseconds = timeMs;
            // The frame of the harness: no CAutomobile::ProcessControl, so it clears what that
            // clears, then CPhysical::RemoveAndAdd of both cars; the last created is stepped first.
            std::vector<sa::VehiclePhysicsState*> order;
            for (const auto& car : cars) {
                car->entityFlags &= ~0x1028u;
                car->frictionMoveSpeed = {};
                car->frictionTurnSpeed = {};
                car->numEntitiesCollided = 0;
                car->damageIntensity = 0.0f;
                world->MutableMatrix(car->worldEntity) = car->matrix;
                world->RemoveAndAddVehicle(car->worldEntity);
                order.insert(order.begin(), car.get());
            }
            if (traceAt && traceAt == std::to_string(scenes - 1) + ":" + std::to_string(sceneFrame)) {
                std::cerr << "before: " << states() << '\n';
            }
            if (traceAt && traceAt == std::to_string(scenes - 1) + ":" + std::to_string(sceneFrame)) {
                // The passes one by one with the car after each, as the --trace of the oracle prints.
                sa::objphys::gTrace = [](const char* what, std::int32_t self, const sa::Vector3& move,
                                         const sa::Vector3& turn, std::uint32_t flags) {
                    std::cerr << "  " << what << ' ' << self << ' ' << Hex(move.x) << ' ' << Hex(move.y) << ' '
                              << Hex(move.z) << ' ' << Hex(turn.x) << ' ' << Hex(turn.y) << ' ' << Hex(turn.z) << ' '
                              << Dword(flags) << std::endl;
                };
                const auto stage = [&](const char* label, const sa::VehiclePhysicsState& car) {
                    std::cerr << label << ' ' << car.worldEntity << ": " << Hex(car.matrix.position.x) << ' '
                              << Hex(car.matrix.position.y) << ' ' << Hex(car.matrix.position.z) << " |";
                    for (const sa::Vector3& v : {car.moveSpeed, car.turnSpeed, car.frictionMoveSpeed, car.frictionTurnSpeed}) {
                        std::cerr << ' ' << Hex(v.x) << ' ' << Hex(v.y) << ' ' << Hex(v.z);
                    }
                    std::cerr << " | " << Dword(car.entityFlags) << std::endl;
                };
                const auto safe = [](const sa::VehiclePhysicsState& car) {
                    return (car.entityFlags & sa::VehicleEntityFlag::kIsInSafePosition) != 0;
                };
                vehicles->noMoreCollisionTorque = false;
                for (int pass = 0; pass < 5; ++pass) {
                    for (auto* car : order) {
                        if (!safe(*car)) {
                            vehicles->ProcessCollision(*car);
                            stage("collision", *car);
                        }
                    }
                    vehicles->noMoreCollisionTorque = true;
                }
                for (auto* car : order) {
                    if (!safe(*car)) {
                        car->entityFlags |= sa::VehicleEntityFlag::kIsStuck;
                        vehicles->ProcessCollision(*car);
                        stage("stuck collision", *car);
                        if (!safe(*car)) {
                            car->entityFlags |= sa::VehicleEntityFlag::kIsStuck;
                        }
                    }
                }
                vehicles->secondShift = false;
                for (auto* car : order) {
                    if (!safe(*car)) {
                        vehicles->ProcessShift(*car);
                        stage("shift", *car);
                        if (!safe(*car)) {
                            car->entityFlags |= sa::VehicleEntityFlag::kIsStuck;
                        }
                    }
                }
            }
            vehicles->ProcessCollisionPasses(order);
            sa::objphys::gTrace = nullptr;
            ++frames;
            bool touched = false, impact = false;
            for (const auto& car : cars) {
                for (std::uint8_t i = 0; i < car->numEntitiesCollided; ++i) {
                    touched = touched || world->KindAt(car->collidedEntities[i]) == sa::CollisionWorld::EntityKind::Vehicle;
                }
                impact = impact || (car->damageIntensity > 0.0f && car->damageEntity >= 0 &&
                                    world->KindAt(car->damageEntity) == sa::CollisionWorld::EntityKind::Vehicle);
            }
            touching += touched;
            impacts += impact;
            const std::string actual = states();
            if (actual != expected) {
                fail(FirstDifference(actual, expected));
            }
            ++sceneFrame;
        }
    }
    if (vehicles) {
        unported += vehicles->unportedPaths + physics->unportedResponses;
    }
    std::cout << scenes << " scenes, " << frames << " frames, " << touching << " with the cars touching, " << impacts
              << " with an impact between them, " << failedScenes << " scenes differ, " << unported
              << " unported paths reached\n";
    return failedScenes == 0 && scenes > 0 && impacts > 0 ? 0 : 1;
}

// A handling line of the handling.cfg layout with values of this test; the loader accepts only
// identifiers of its fixed table, so the line borrows LANDSTAL.
std::string HandlingLine() {
    return "LANDSTAL 1500 3500 2.0 0 0 -.1 75 .75 .8 .5 5 160 20 10 R"
           " P 8 .55 0 30 1.2 .1 5 .3 -.15 .5 0 .25 .5 20000 0 0 1 1 0";
}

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

// Two cars on flat ground stepped by whole frames (ProcessControl with its gravity and
// suspension, then the passes over both): the one behind runs into the one that stands with its
// handbrake on; they record each other, exchange speed and never end up inside one another.
void Behaviour() {
    sa::HandlingDataMgr handling;
    Check(handling.LoadHandlingData(HandlingLine() + "\n"), "test handling loads");
    const sa::VehicleHandling& h = handling.Vehicles()[0];
    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    surfaces.LoadAdhesiveLimits("Rubber 4.0\nHard 3.0 2.0\nRoad 4.0 3.0 6.0\nLoose 3.0 3.0 2.0 1.0\n"
                                "Sand 3.0 3.0 2.0 1.0 1.0\nWet 2.0 2.0 1.0 1.0 1.0 0.5\n");
    sa::ColModel ground;
    ground.boxes.push_back({{-200.0f, -200.0f, -2.0f}, {200.0f, 200.0f, 0.0f}, {1, 0, 0, 0}});
    ground.boxMin = {-200.0f, -200.0f, -2.0f};
    ground.boxMax = {200.0f, 200.0f, 0.0f};
    ground.sphereCentre = {0.0f, 0.0f, -1.0f};
    ground.sphereRadius = 283.0f;
    world.AddBuilding({world.AddModel(ground), sa::Matrix{}, true});
    sa::PedPhysicsWorld physics(world, surfaces);
    sa::VehiclePhysicsWorld vehicles(world, surfaces);
    vehicles.objects = &physics;
    std::vector<sa::VehiclePhysicsState> cars;
    cars.push_back(sa::MakeAutomobile(TestModel(), h, {0.0f, 0.0f, 1.2f}, 0.0f));
    cars.push_back(sa::MakeAutomobile(TestModel(), h, {0.2f, 12.0f, 1.2f}, 0.0f));
    const auto modelIndex = world.AddModel(cars[0].collision);
    for (auto& car : cars) {
        car.worldEntity = world.AddVehicle({modelIndex, car.matrix, true});
    }
    const std::function<sa::VehiclePhysicsState*(std::int32_t)> lookup = [&](std::int32_t entity) {
        for (auto& car : cars) {
            if (car.worldEntity == entity) {
                return &car;
            }
        }
        return static_cast<sa::VehiclePhysicsState*>(nullptr);
    };
    sa::VehicleFrameInput input;
    sa::VehiclePhysicsState* const order[]{&cars[1], &cars[0]};
    float closest = 100.0f, fastest = 0.0f;
    bool recorded = false;
    const auto frame = [&](bool collide) {
        input.timeInMilliseconds += 20;
        vehicles.vehicleAt = collide ? lookup : nullptr;
        for (std::size_t i = 0; i < cars.size(); ++i) {
            input.pad = {};
            input.pad.accelerate = i == 0 && input.timeInMilliseconds > 2000 ? 255 : 0;
            input.pad.handbrake = i == 1;
            vehicles.ProcessControl(cars[i], input);
        }
        vehicles.ProcessCollisionPasses(order);
        for (auto& car : cars) {
            world.MutableMatrix(car.worldEntity) = car.matrix;
            world.RemoveAndAddVehicle(car.worldEntity);
            for (std::uint8_t i = 0; i < car.numEntitiesCollided; ++i) {
                recorded = recorded || world.KindAt(car.collidedEntities[i]) == sa::CollisionWorld::EntityKind::Vehicle;
            }
        }
        const float gap = cars[1].matrix.position.y - cars[0].matrix.position.y;
        closest = gap < closest ? gap : closest;
        fastest = cars[0].moveSpeed.y > fastest ? cars[0].moveSpeed.y : fastest;
    };
    for (int i = 0; i < 300; ++i) {
        frame(true);
    }
    Check(fastest > 0.1f, "the car behind got up to speed (" + std::to_string(fastest) + ")");
    Check(recorded, "the cars recorded each other");
    // The collision spheres of the two (radius 0.5, 1.6 from the centres) meet at 4.2; the
    // passes leave the cars up to a shift apart.
    Check(closest > 3.2f, "the car behind stays out of the car ahead (closest " + std::to_string(closest) + ")");
    Check(cars[1].matrix.position.y > 12.1f,
          "the car ahead was pushed (y " + std::to_string(cars[1].matrix.position.y) + ")");
    // Without the vehicle lists the same run goes straight through.
    const std::int32_t first = cars[0].worldEntity, second = cars[1].worldEntity;
    cars[0] = sa::MakeAutomobile(TestModel(), h, {0.0f, 0.0f, 1.2f}, 0.0f);
    cars[1] = sa::MakeAutomobile(TestModel(), h, {0.2f, 12.0f, 1.2f}, 0.0f);
    cars[0].worldEntity = first;
    cars[1].worldEntity = second;
    input.timeInMilliseconds = 0;
    closest = 100.0f;
    for (int i = 0; i < 300; ++i) {
        frame(false);
    }
    Check(closest < 1.0f, "without vehicleAt the cars pass through each other (closest " + std::to_string(closest) + ")");
}

// sa::ProcessVehicleCollisionPasses with a physics world per car (as the host gives each car one)
// runs the same passes as VehiclePhysicsWorld::ProcessCollisionPasses with one world: the pair
// ends bit for bit where the shared world leaves it.
void SeparateWorlds() {
    sa::HandlingDataMgr handling;
    Check(handling.LoadHandlingData(HandlingLine() + "\n"), "test handling loads");
    const sa::VehicleHandling& h = handling.Vehicles()[0];
    sa::SurfaceInfos surfaces;
    surfaces.LoadAdhesiveLimits("Rubber 4.0\nHard 3.0 2.0\nRoad 4.0 3.0 6.0\nLoose 3.0 3.0 2.0 1.0\n"
                                "Sand 3.0 3.0 2.0 1.0 1.0\nWet 2.0 2.0 1.0 1.0 1.0 0.5\n");
    sa::ColModel ground;
    ground.boxes.push_back({{-200.0f, -200.0f, -2.0f}, {200.0f, 200.0f, 0.0f}, {1, 0, 0, 0}});
    ground.boxMin = {-200.0f, -200.0f, -2.0f};
    ground.boxMax = {200.0f, 200.0f, 0.0f};
    ground.sphereCentre = {0.0f, 0.0f, -1.0f};
    ground.sphereRadius = 283.0f;
    const auto run = [&](bool separate) {
        sa::CollisionWorld world;
        world.AddBuilding({world.AddModel(ground), sa::Matrix{}, true});
        sa::PedPhysicsWorld physics(world, surfaces);
        sa::VehiclePhysicsWorld first(world, surfaces), second(world, surfaces);
        std::vector<sa::VehiclePhysicsState> cars;
        cars.push_back(sa::MakeAutomobile(TestModel(), h, {0.0f, 0.0f, 1.2f}, 0.0f));
        cars.push_back(sa::MakeAutomobile(TestModel(), h, {0.2f, 12.0f, 1.2f}, 0.0f));
        const auto modelIndex = world.AddModel(cars[0].collision);
        for (auto& car : cars) {
            car.worldEntity = world.AddVehicle({modelIndex, car.matrix, true});
        }
        const std::function<sa::VehiclePhysicsState*(std::int32_t)> lookup = [&](std::int32_t entity) {
            for (auto& car : cars) {
                if (car.worldEntity == entity) {
                    return &car;
                }
            }
            return static_cast<sa::VehiclePhysicsState*>(nullptr);
        };
        sa::VehiclePhysicsWorld* worlds[2]{&first, separate ? &second : &first};
        for (sa::VehiclePhysicsWorld* w : worlds) {
            w->objects = &physics;
            w->vehicleAt = lookup;
        }
        sa::VehicleFrameInput input;
        for (int frame = 0; frame < 300; ++frame) {
            input.timeInMilliseconds += 20;
            for (std::size_t i = 0; i < cars.size(); ++i) {
                input.pad = {};
                input.pad.accelerate = i == 0 && input.timeInMilliseconds > 2000 ? 255 : 0;
                input.pad.handbrake = i == 1;
                // ProcessWheel's static is one for every vehicle in the exe.
                worlds[i]->wheelAlreadySkidding = worlds[0]->wheelAlreadySkidding;
                worlds[i]->ProcessControl(cars[i], input);
                worlds[0]->wheelAlreadySkidding = worlds[i]->wheelAlreadySkidding;
            }
            if (separate) {
                const sa::VehiclePassEntry order[]{{worlds[1], &cars[1]}, {worlds[0], &cars[0]}};
                sa::ProcessVehicleCollisionPasses(order);
            } else {
                sa::VehiclePhysicsState* const order[]{&cars[1], &cars[0]};
                first.ProcessCollisionPasses(order);
            }
            for (auto& car : cars) {
                world.MutableMatrix(car.worldEntity) = car.matrix;
                world.RemoveAndAddVehicle(car.worldEntity);
            }
        }
        return cars;
    };
    const std::vector<sa::VehiclePhysicsState> shared = run(false), own = run(true);
    for (std::size_t i = 0; i < shared.size(); ++i) {
        const sa::Vector3& a = shared[i].matrix.position;
        const sa::Vector3& b = own[i].matrix.position;
        const sa::Vector3& va = shared[i].moveSpeed;
        const sa::Vector3& vb = own[i].moveSpeed;
        Check(std::memcmp(&a, &b, sizeof a) == 0 && std::memcmp(&va, &vb, sizeof va) == 0,
              "car " + std::to_string(i) + " ends alike with a world per car (y " + std::to_string(a.y) + " / " +
                  std::to_string(b.y) + ")");
    }
    Check(shared[1].matrix.position.y > 12.1f, "the car ahead was pushed in the shared run");
}

}

int main(int argc, char** argv) {
    if (argc == 3) {
        return Compare(argv[1], argv[2]);
    }
    Behaviour();
    SeparateWorlds();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "car_car_behavior passed\n";
    return 0;
}
