#include "PedPhysics.h"
#include "PedVehicles.h"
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
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// The walking ped against vehicles: behaviour checks on a synthetic car, and with a fixture
// from tools/prepare_ped_vehicles_oracle.py a frame-by-frame comparison with gta_sa.exe 1.0 US
// run in Unicorn: a real CAutomobile parked or moving on the player's own map. Arguments for the
// comparison: fixture file, converted content folder. The "carpass-multi" scenes of
// tools/prepare_car_ped_pass_oracle.py hold two or three peds at once: they collide with each
// other and the car's pass walks all of them.
// The core's debugging hook (ObjectPhysicsInternal.h): called at the entry of the CPhysical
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

// The ped state in PedVehiclesOracle.ped_state's order: prepare_ped_physics_oracle.py's
// STATE_FIELDS, the stand (entity, offset, current and aiming rotation) and the contact surface
// brightness.
std::string SerialisePed(const sa::PedPhysicsState& p) {
    std::ostringstream out;
    const auto& m = p.matrix;
    const float floats[] = {m.position.x, m.position.y, m.position.z, m.right.x, m.right.y, m.right.z,
                            m.forward.x, m.forward.y, m.forward.z, m.up.x, m.up.y, m.up.z,
                            p.moveSpeed.x, p.moveSpeed.y, p.moveSpeed.z, p.turnSpeed.x, p.turnSpeed.y, p.turnSpeed.z,
                            p.frictionMoveSpeed.x, p.frictionMoveSpeed.y, p.frictionMoveSpeed.z,
                            p.frictionTurnSpeed.x, p.frictionTurnSpeed.y, p.frictionTurnSpeed.z, p.elasticity};
    for (const float f : floats) {
        out << Hex(f) << ' ';
    }
    out << Dword(p.entityFlags) << ' ' << Dword(p.physicalFlags);
    for (const auto f : p.pedFlags) {
        out << ' ' << Dword(f);
    }
    for (const float f : {p.animMovingShiftX, p.animMovingShiftY, p.groundNormal.x, p.groundNormal.y,
                          p.groundNormal.z, p.ceilingZ}) {
        out << ' ' << Hex(f);
    }
    out << ' ' << int{p.contactSurface} << ' ' << p.contactEntity << ' ' << p.lastCollisionTime << ' '
        << int{p.numEntitiesCollided};
    for (const auto e : p.collidedEntities) {
        out << ' ' << e;
    }
    out << ' ' << Hex(p.damageIntensity) << ' ' << p.damageEntity << ' ' << p.pieceType;
    for (const float f : {p.lastCollisionImpactVelocity.x, p.lastCollisionImpactVelocity.y,
                          p.lastCollisionImpactVelocity.z, p.lastCollisionPosn.x, p.lastCollisionPosn.y,
                          p.lastCollisionPosn.z, p.movingSpeed}) {
        out << ' ' << Hex(f);
    }
    out << ' ' << p.standingOnEntity;
    for (const float f : {p.standingOnOffset.x, p.standingOnOffset.y, p.standingOnOffset.z, p.currentRotation,
                          p.aimingRotation, p.contactSurfaceBrightness}) {
        out << ' ' << Hex(f);
    }
    return out.str();
}

void ParsePed(std::istream& in, sa::PedPhysicsState& p) {
    p.matrix.position = V(in);
    p.matrix.right = V(in);
    p.matrix.forward = V(in);
    p.matrix.up = V(in);
    p.moveSpeed = V(in);
    p.turnSpeed = V(in);
    p.frictionMoveSpeed = V(in);
    p.frictionTurnSpeed = V(in);
    p.elasticity = F(in);
    p.entityFlags = U(in);
    p.physicalFlags = U(in);
    for (auto& f : p.pedFlags) {
        f = U(in);
    }
    p.animMovingShiftX = F(in);
    p.animMovingShiftY = F(in);
    p.groundNormal = V(in);
    p.ceilingZ = F(in);
    int surface = 0, collided = 0;
    in >> surface >> p.contactEntity >> p.lastCollisionTime >> collided;
    p.contactSurface = static_cast<std::uint8_t>(surface);
    p.numEntitiesCollided = static_cast<std::uint8_t>(collided);
    for (auto& e : p.collidedEntities) {
        in >> e;
    }
    p.damageIntensity = F(in);
    in >> p.damageEntity >> p.pieceType;
    p.lastCollisionImpactVelocity = V(in);
    p.lastCollisionPosn = V(in);
    p.movingSpeed = F(in);
    in >> p.standingOnEntity;
    p.standingOnOffset = V(in);
    p.currentRotation = F(in);
    p.aimingRotation = F(in);
    p.contactSurfaceBrightness = F(in);
}

// The car in PedVehiclesOracle.car_state's order.
std::string SerialiseCar(const sa::PedPhysicsVehicle& v, const sa::Matrix& m) {
    std::ostringstream out;
    out << Hex(m.position.x) << ' ' << Hex(m.position.y) << ' ' << Hex(m.position.z) << ' ' << Dword(v.entityFlags)
        << ' ' << Dword(v.physicalFlags) << ' ' << int{v.status};
    for (const float f : {v.moveSpeed.x, v.moveSpeed.y, v.moveSpeed.z, v.turnSpeed.x, v.turnSpeed.y, v.turnSpeed.z,
                          v.frictionMoveSpeed.x, v.frictionMoveSpeed.y, v.frictionMoveSpeed.z,
                          v.frictionTurnSpeed.x, v.frictionTurnSpeed.y, v.frictionTurnSpeed.z}) {
        out << ' ' << Hex(f);
    }
    out << ' ' << v.lastCollisionTime << ' ' << int{v.numEntitiesCollided};
    for (const auto e : v.collidedEntities) {
        out << ' ' << e;
    }
    out << ' ' << Hex(v.damageIntensity) << ' ' << v.damageEntity << ' ' << v.pieceType;
    for (const float f : {v.lastCollisionImpactVelocity.x, v.lastCollisionImpactVelocity.y,
                          v.lastCollisionImpactVelocity.z, v.lastCollisionPosn.x, v.lastCollisionPosn.y,
                          v.lastCollisionPosn.z}) {
        out << ' ' << Hex(f);
    }
    out << ' ' << int{v.inMovingList} << ' ' << v.entityIgnoredCollision;
    return out.str();
}

std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

std::string Trim(std::string text) {
    const auto first = text.find_first_not_of(' ');
    if (first == std::string::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(' ');
    return text.substr(first, last - first + 1);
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

// The harness's move of the car between frames (the oracle's move_car): position += time step *
// move speed, each product rounded to float before the sum; then CPhysical::RemoveAndAdd.
void MoveCar(sa::CollisionWorld& world, const sa::PedPhysicsVehicle& v, std::int32_t entity, float timeStep) {
    sa::Vector3& p = world.MutableMatrix(entity).position;
    const float dx = timeStep * v.moveSpeed.x;
    const float dy = timeStep * v.moveSpeed.y;
    const float dz = timeStep * v.moveSpeed.z;
    p = {dx + p.x, dy + p.y, dz + p.z};
    world.RemoveAndAddVehicle(entity);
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
    // tools/prepare_car_ped_pass_oracle.py ("carpass" scenes): the car's own collision passes
    // against the ped, and the intensities it hands to CPed::KillPedWithCar.
    std::unique_ptr<sa::VehiclePhysicsWorld> vehicles;
    std::vector<float> kills;
    std::vector<std::int32_t> killTargets;
    // The scenes with several peds: the peds in creation order (the first is the world's own
    // ped, the others have ids of their own) and in the order CWorld::Process steps them.
    std::vector<std::unique_ptr<sa::PedPhysicsState>> peds;
    std::vector<sa::PedPhysicsState*> order;
    std::vector<const sa::PedPhysicsState*> pushers;  // their tasks set CPed::bPushOtherPeds every frame
    std::vector<std::string> pedsAfterFrame;
    bool multi = false;
    int multiFrames = 0, pedTouches = 0;
    bool carPass = false;
    int carTouches = 0, unsafePeds = 0, killCalls = 0;
    sa::PedPhysicsState ped;
    sa::VehiclePhysicsState car;
    sa::VehicleModelSetup model;
    sa::VehicleHandling handling{};
    std::int32_t carEntity = -1;
    int pedType = 0;
    bool sceneFailed = false;
    int scenes = 0, frames = 0, failedScenes = 0, sceneFrame = 0, unportedScenes = 0;
    int touching = 0, standing = 0, pushed = 0, realPhysics = 0;
    std::string line, sceneKind;
    const auto fail = [&](const std::string& message) {
        sceneFailed = true;
        ++failedScenes;
        if (failedScenes <= 10) {
            std::cerr << "scene " << scenes - 1 << " (" << sceneKind << "): " << message << '\n';
        }
    };
    // SA_CAR_PASS_TRACE=scene:frame: the car's passes one by one with the car after each, as the
    // oracle's --trace prints them; the car and the peds are put back afterwards.
    const auto traceCarPasses = [&] {
        const auto stage = [&](const char* label) {
            std::cerr << label << ": " << Hex(car.matrix.position.x) << ' ' << Hex(car.matrix.position.y)
                      << ' ' << Hex(car.matrix.position.z) << " | " << Hex(car.moveSpeed.x) << ' '
                      << Hex(car.moveSpeed.y) << ' ' << Hex(car.moveSpeed.z) << ' ' << Hex(car.turnSpeed.x)
                      << ' ' << Hex(car.turnSpeed.y) << ' ' << Hex(car.turnSpeed.z) << ' '
                      << Hex(car.frictionMoveSpeed.x) << ' ' << Hex(car.frictionMoveSpeed.y) << ' '
                      << Hex(car.frictionMoveSpeed.z) << ' ' << Hex(car.frictionTurnSpeed.x) << ' '
                      << Hex(car.frictionTurnSpeed.y) << ' ' << Hex(car.frictionTurnSpeed.z) << " | "
                      << Dword(car.entityFlags) << std::endl;
        };
        const auto safe = [&] { return (car.entityFlags & sa::VehicleEntityFlag::kIsInSafePosition) != 0; };
        const sa::VehiclePhysicsState copy = car;
        const sa::PedPhysicsState pedCopy = ped;
        std::vector<sa::PedPhysicsState> copies;
        for (const auto& state : peds) {
            copies.push_back(*state);
        }
        stage("start");
        const bool second = vehicles->secondShift;
        vehicles->noMoreCollisionTorque = false;
        for (int pass = 0; pass < 5 && !safe(); ++pass) {
            vehicles->ProcessCollision(car);
            stage("collision");
            vehicles->noMoreCollisionTorque = true;
        }
        if (!safe()) {
            car.entityFlags |= sa::VehicleEntityFlag::kIsStuck;
            vehicles->ProcessCollision(car);
            stage("stuck collision");
        }
        for (int pass = 0; pass < 2 && !safe(); ++pass) {
            car.entityFlags |= sa::VehicleEntityFlag::kIsStuck;
            vehicles->secondShift = pass == 1;
            vehicles->ProcessShift(car);
            stage(pass == 0 ? "shift" : "second shift");
        }
        car = copy;
        ped = pedCopy;
        for (std::size_t i = 0; i < peds.size(); ++i) {
            *peds[i] = copies[i];
        }
        kills.clear();
        killTargets.clear();
        vehicles->secondShift = second;
    };
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "scene") {
            int index = 0, handlingIndex = 0, count = 0;
            std::string name;
            in >> index >> name >> handlingIndex >> sceneKind >> pedType >> count;
            world = std::make_unique<sa::CollisionWorld>();
            physics = std::make_unique<sa::PedPhysicsWorld>(*world, surfaces);
            carPass = sceneKind.rfind("carpass", 0) == 0;
            multi = sceneKind.rfind("carpass-multi", 0) == 0;
            peds.clear();
            order.clear();
            pushers.clear();
            vehicles = std::make_unique<sa::VehiclePhysicsWorld>(*world, surfaces);
            if (carPass) {
                vehicles->objects = physics.get();
                vehicles->pedWorld = physics.get();
                vehicles->pedHit = [&kills, &killTargets](sa::VehiclePhysicsState&, sa::PedPhysicsState& hit,
                                                         float intensity) {
                    kills.push_back(intensity);
                    killTargets.push_back(hit.worldId);
                };
            }
            sceneFailed = false;
            sceneFrame = 0;
            carEntity = -1;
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
            // The host's path: MakeAutomobile, then the ped world's copy of its CPhysical state.
            const sa::Matrix m = ReadMatrix(in);
            int status = 0, modelId = 0;
            in >> status;
            const std::uint32_t eflags = U(in), pflags = U(in);
            const float mass = F(in), turnMass = F(in), elasticity = F(in);
            const sa::Vector3 com = V(in);
            const float brightness = F(in);
            const sa::Vector3 move = V(in), turn = V(in);
            in >> modelId;
            car = sa::MakeAutomobile(model, handling, m.position, 0.0f);
            car.matrix = m;
            car.status = static_cast<std::uint8_t>(status);
            car.entityFlags = eflags;
            car.contactSurfaceBrightness = brightness;
            car.moveSpeed = move;
            car.turnSpeed = turn;
            if (car.physicalFlags != pflags || car.mass != mass || car.turnMass != turnMass ||
                car.elasticity != elasticity || car.centreOfMass.x != com.x || car.centreOfMass.y != com.y ||
                car.centreOfMass.z != com.z) {
                fail("MakeAutomobile's CPhysical fields differ from the exe's car");
            }
            carEntity = world->AddVehicle({world->AddModel(car.collision), m, true});
            car.worldEntity = carEntity;
            sa::PedPhysicsVehicle mirror;
            sa::SyncPedPhysicsVehicle(car, mirror);
            mirror.modelId = modelId;
            physics->SetVehicle(carEntity, mirror);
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
            if (actual != line.substr(6)) {
                fail("suspension lines " + FirstDifference(actual, line.substr(6)));
            }
        } else if (kind == "ped") {
            int moveState = 1;
            ped = sa::PedPhysicsState{};
            in >> moveState >> ped.vehicle;
            ped.pedType = pedType;
            ped.moveState = moveState;
            ped.status = pedType == 0 || pedType == 1 ? 0 : 4;
            ParsePed(in, ped);
            if (carPass) {
                physics->PlacePed(ped); // the ped lists the car's pass walks
            }
        } else if (kind == "mped") {
            // A ped of a scene with several: type, move state, ped state, whether its tasks set
            // bPushOtherPeds, then the state.
            int type = 0, moveState = 1, pedState = 1, pusher = 0;
            in >> type >> moveState >> pedState >> pusher;
            auto made = std::make_unique<sa::PedPhysicsState>();
            made->pedType = type;
            made->moveState = moveState;
            made->pedState = pedState;
            made->status = type == 0 || type == 1 ? 0 : 4;
            ParsePed(in, *made);
            if (peds.empty()) {
                physics->PlacePed(*made);
            } else {
                physics->AddPed(*made);
            }
            peds.push_back(std::move(made));
            order.insert(order.begin(), peds.back().get());  // CPhysical::AddToMovingList: at the head
            if (pusher) {
                pushers.push_back(peds.back().get());
            }
        } else if (kind == "mstep") {
            if (sceneFailed) {
                continue;
            }
            float timeStep = F(in);
            std::uint32_t timeMs = 0;
            in >> timeMs;
            std::vector<sa::PedPhysicsFrameInput> inputs(peds.size());
            for (std::size_t i = 0; i < peds.size(); ++i) {
                inputs[i].timeStep = timeStep;
                inputs[i].timeInMilliseconds = timeMs;
                inputs[i].rootShiftX = F(in);
                inputs[i].rootShiftY = F(in);
                peds[i]->currentRotation = F(in);
            }
            std::string equals, rest;
            in >> equals;
            std::getline(in, rest);
            const auto first = rest.find(" ; ");
            const auto second = rest.find(" ; ", first + 3);
            const std::string expectedPeds = Trim(rest.substr(0, first));
            const std::string expectedCar = Trim(rest.substr(first + 3, second - first - 3));
            if (sceneKind == "carpass-multi-soft") {
                peds[1]->entityFlags |= sa::PedEntityFlag::kIsStuck;  // the harness keeps it stuck
            }
            const std::uint32_t before = vehicles->unportedPaths + physics->unportedResponses +
                physics->unportedSoftCollisions;
            // SA_CAR_PASS_TRACE=scene:frame prints every CPhysical routine of that frame, to set
            // against the oracle's --trace.
            const char* trace = std::getenv("SA_CAR_PASS_TRACE");
            sa::objphys::gTrace = nullptr;
            if (trace && trace == std::to_string(scenes - 1) + ":" + std::to_string(sceneFrame)) {
                sa::objphys::gTrace = [](const char* what, std::int32_t self, const sa::Vector3& move,
                                         const sa::Vector3& turn, std::uint32_t flags) {
                    std::cerr << "  " << what << ' ' << self << ": " << Hex(move.x) << ' ' << Hex(move.y) << ' '
                              << Hex(move.z) << ' ' << Hex(turn.x) << ' ' << Hex(turn.y) << ' ' << Hex(turn.z) << " | "
                              << Dword(flags) << std::endl;
                };
            }
            const auto inputOf = [&](const sa::PedPhysicsState* state) -> const sa::PedPhysicsFrameInput& {
                for (std::size_t i = 0; i < peds.size(); ++i) {
                    if (peds[i].get() == state) {
                        return inputs[i];
                    }
                }
                return inputs[0];
            };
            // CWorld::Process: ProcessControl of every moving entity, the postponed ones again,
            // then each pass over all of them. CPed::ProcessControl clears bPushOtherPeds; the
            // tasks of a pushing ped set it again at CPedIntelligence::Process.
            const sa::PedIntelligenceHook tasks = [&](sa::PedPhysicsState& stepped, sa::PedPhysicsFrameInput&) {
                for (const sa::PedPhysicsState* pusher : pushers) {
                    if (pusher == &stepped) {
                        stepped.pedFlags[2] |= 0x80000000u;
                    }
                }
            };
            for (sa::PedPhysicsState* state : order) {
                physics->ProcessControl(*state, inputOf(state), tasks);
            }
            for (sa::PedPhysicsState* state : order) {
                if ((state->entityFlags & sa::PedEntityFlag::kWasPostponed) != 0) {
                    physics->forceProcessControl = true;
                    physics->ProcessControl(*state, inputOf(state), tasks);
                    physics->forceProcessControl = false;
                }
            }
            physics->ProcessCollisionPasses(order);
            ++sceneFrame;
            ++frames;
            ++multiFrames;
            pedsAfterFrame.clear();
            for (const auto& state : peds) {
                pedsAfterFrame.push_back(SerialisePed(*state));
                for (const auto e : state->collidedEntities) {
                    pedTouches += sa::IsPedPhysicsPed(e);
                }
            }
            // The car's own passes against every ped of the lists.
            sa::PedPhysicsVehicle& mirror = physics->Vehicle(carEntity);
            sa::ApplyPedPhysicsVehicle(mirror, car);
            car.entityFlags &= ~0x1028u;
            car.frictionMoveSpeed = {};
            car.frictionTurnSpeed = {};
            vehicles->timeStep = timeStep;
            vehicles->timeInMilliseconds = timeMs;
            kills.clear();
            killTargets.clear();
            vehicles->secondShift = physics->secondShift;
            if (sa::objphys::gTrace) {
                traceCarPasses();
            }
            vehicles->ProcessCollisionPasses(car);
            car.entityFlags &= ~sa::VehicleEntityFlag::kIsInSafePosition;
            world->MutableMatrix(carEntity) = car.matrix;
            world->RemoveAndAddVehicle(carEntity);
            const std::int32_t modelId = mirror.modelId;
            sa::SyncPedPhysicsVehicle(car, mirror);
            mirror.modelId = modelId;
            // The oracle reads the car here, before the peds it took out of their safe positions
            // run their passes again (which may push the car back).
            const std::string actualCar = SerialiseCar(mirror, world->BuildingAt(carEntity).matrix);
            bool unsafe = false;
            for (const auto& state : peds) {
                unsafe = unsafe || (state->entityFlags & sa::PedEntityFlag::kIsInSafePosition) == 0;
            }
            if (unsafe) {
                physics->ProcessCollisionPasses(order);
            }
            if (vehicles->unportedPaths + physics->unportedResponses + physics->unportedSoftCollisions != before) {
                sceneFailed = true;
                ++unportedScenes;
                if (std::getenv("SA_PED_PHYSICS_VERBOSE")) {
                    std::cerr << "scene " << scenes - 1 << " frame " << sceneFrame - 1 << ": unported vehicle paths "
                              << vehicles->unportedPaths << ", responses " << physics->unportedResponses
                              << ", soft collisions " << physics->unportedSoftCollisions << std::endl;
                }
                continue;
            }
            unsafePeds += unsafe;
            killCalls += static_cast<int>(kills.size());
            for (const auto e : car.collidedEntities) {
                carTouches += sa::IsPedPhysicsPed(e);
            }
            std::string actualPeds;
            for (const auto& text : pedsAfterFrame) {
                actualPeds += (actualPeds.empty() ? "" : " | ") + text;
            }
            if (actualPeds != expectedPeds) {
                fail("frame " + std::to_string(sceneFrame - 1) + " peds " + FirstDifference(actualPeds, expectedPeds));
                if (std::getenv("SA_PED_PHYSICS_VERBOSE")) {
                    std::cerr << "  port " << actualPeds << "\n  exe  " << expectedPeds << '\n';
                }
                continue;
            }
            if (actualCar != expectedCar) {
                fail("frame " + std::to_string(sceneFrame - 1) + " car " + FirstDifference(actualCar, expectedCar));
            }
        } else if (kind == "mpass") {
            // After the car's own passes: its axes, every ped, KillPedWithCar's peds and intensities.
            if (sceneFailed) {
                continue;
            }
            std::string rest;
            std::getline(in, rest);
            const auto first = rest.find(" ; ");
            const auto second = rest.find(" ; ", first + 3);
            const std::string expectedAxes = Trim(rest.substr(0, first));
            const std::string expectedPeds = Trim(rest.substr(first + 3, second - first - 3));
            const std::string expectedKills = Trim(rest.substr(second + 3));
            std::ostringstream axes;
            const sa::Matrix& m = car.matrix;
            for (const float f : {m.right.x, m.right.y, m.right.z, m.forward.x, m.forward.y, m.forward.z, m.up.x,
                                  m.up.y, m.up.z}) {
                axes << Hex(f) << ' ';
            }
            if (Trim(axes.str()) != expectedAxes) {
                fail("frame " + std::to_string(sceneFrame - 1) + " car axes after its pass " +
                     FirstDifference(Trim(axes.str()), expectedAxes));
                continue;
            }
            std::string actualPeds;
            for (const auto& state : peds) {
                actualPeds += (actualPeds.empty() ? "" : " | ") + SerialisePed(*state);
            }
            if (actualPeds != expectedPeds) {
                fail("frame " + std::to_string(sceneFrame - 1) + " peds after the car's pass " +
                     FirstDifference(actualPeds, expectedPeds));
                if (std::getenv("SA_PED_PHYSICS_VERBOSE")) {
                    std::cerr << "  port " << actualPeds << "\n  exe  " << expectedPeds << '\n';
                }
                continue;
            }
            std::string actualKills = std::to_string(kills.size());
            for (std::size_t i = 0; i < kills.size(); ++i) {
                actualKills += ' ' + std::to_string(killTargets[i]) + ' ' + Hex(kills[i]);
            }
            if (actualKills != expectedKills) {
                fail("frame " + std::to_string(sceneFrame - 1) + " KillPedWithCar " + actualKills + " vs " +
                     expectedKills);
            }
        } else if (kind == "carstate") {
            const std::string actual = SerialiseCar(physics->Vehicle(carEntity), world->BuildingAt(carEntity).matrix);
            if (actual != Trim(line.substr(9))) {
                fail("initial car " + FirstDifference(actual, Trim(line.substr(9))));
            }
        } else if (kind == "step") {
            if (sceneFailed) {
                continue;
            }
            sa::PedPhysicsFrameInput input;
            input.timeStep = F(in);
            in >> input.timeInMilliseconds;
            input.rootShiftX = F(in);
            input.rootShiftY = F(in);
            ped.currentRotation = F(in);
            std::string equals, rest;
            in >> equals;
            std::getline(in, rest);
            const auto first = rest.find(" ; ");
            const auto second = rest.find(" ; ", first + 3);
            const std::string expectedPed = Trim(rest.substr(0, first));
            const std::string expectedCar = Trim(rest.substr(first + 3, second - first - 3));
            const std::string expectedEvents = Trim(rest.substr(second + 3));
            physics->vehiclesToRealPhysics.clear();
            const std::uint32_t unportedBefore = physics->unportedResponses + physics->unportedSoftCollisions;
            physics->ProcessFrame(ped, input);
            ++sceneFrame;
            if (physics->unportedResponses + physics->unportedSoftCollisions != unportedBefore) {
                sceneFailed = true;
                ++unportedScenes;
                continue;
            }
            ++frames;
            sa::PedPhysicsVehicle& mirror = physics->Vehicle(carEntity);
            const std::string pedAfterItsFrame = SerialisePed(ped);
            if (carPass) {
                // The car's own passes as the oracle runs them: what the ped's collision changed,
                // the per-frame resets of the harness, CWorld::Process's passes, then the ped's
                // passes again if the car took it out of its safe position.
                sa::ApplyPedPhysicsVehicle(mirror, car);
                car.entityFlags &= ~0x1028u;
                car.frictionMoveSpeed = {};
                car.frictionTurnSpeed = {};
                vehicles->timeStep = input.timeStep;
                vehicles->timeInMilliseconds = input.timeInMilliseconds;
                kills.clear();
                killTargets.clear();
                physics->PedRemoveAndAdd(ped);
                // CWorld::bSecondShift is one global: it still holds what the ped's passes left
                // (true after the first frame; CWorld::Process never clears it after the second shift).
                vehicles->secondShift = physics->secondShift;
                const std::uint32_t before = vehicles->unportedPaths + physics->unportedResponses +
                    physics->unportedSoftCollisions;
                if (const char* trace = std::getenv("SA_CAR_PASS_TRACE");
                    trace && trace == std::to_string(scenes - 1) + ":" + std::to_string(sceneFrame - 1)) {
                    traceCarPasses();
                }
                vehicles->ProcessCollisionPasses(car);
                car.entityFlags &= ~sa::VehicleEntityFlag::kIsInSafePosition;
                world->MutableMatrix(carEntity) = car.matrix;
                world->RemoveAndAddVehicle(carEntity);
                const std::int32_t modelId = mirror.modelId;
                sa::SyncPedPhysicsVehicle(car, mirror);
                mirror.modelId = modelId;
                const bool unsafe = (ped.entityFlags & sa::PedEntityFlag::kIsInSafePosition) == 0;
                if (unsafe) {
                    physics->ProcessCollisionPasses(ped);
                }
                if (vehicles->unportedPaths + physics->unportedResponses + physics->unportedSoftCollisions != before) {
                    sceneFailed = true;
                    ++unportedScenes;
                    if (std::getenv("SA_PED_PHYSICS_VERBOSE")) {
                        std::cerr << "scene " << scenes - 1 << " frame " << sceneFrame - 1 << ": unported vehicle paths "
                                  << vehicles->unportedPaths << ", responses " << physics->unportedResponses
                                  << ", soft collisions " << physics->unportedSoftCollisions << ", ped flags "
                                  << Dword(ped.entityFlags) << ", car flags " << Dword(car.entityFlags) << std::endl;
                    }
                    continue;
                }
                unsafePeds += unsafe;
                killCalls += static_cast<int>(kills.size());
                for (const auto e : car.collidedEntities) {
                    carTouches += e == sa::kPedPhysicsPed;
                }
            } else {
                MoveCar(*world, mirror, carEntity, input.timeStep);
            }
            for (const auto e : ped.collidedEntities) {
                touching += e == carEntity;
            }
            standing += ped.standingOnEntity == carEntity;
            pushed += mirror.moveSpeed.x != 0.0f || mirror.moveSpeed.y != 0.0f;
            realPhysics += static_cast<int>(physics->vehiclesToRealPhysics.size());
            const std::string actualPed = pedAfterItsFrame;
            if (actualPed != expectedPed) {
                fail("frame " + std::to_string(sceneFrame - 1) + " ped " + FirstDifference(actualPed, expectedPed));
                if (std::getenv("SA_PED_PHYSICS_VERBOSE")) {
                    std::cerr << "  port " << actualPed << "\n  exe  " << expectedPed << '\n';
                }
                continue;
            }
            const std::string actualCar = SerialiseCar(mirror, world->BuildingAt(carEntity).matrix);
            if (actualCar != expectedCar) {
                fail("frame " + std::to_string(sceneFrame - 1) + " car " + FirstDifference(actualCar, expectedCar));
                continue;
            }
            std::string events = std::to_string(physics->vehiclesToRealPhysics.size());
            for (const auto e : physics->vehiclesToRealPhysics) {
                events += ' ' + std::to_string(e);
            }
            if (events != expectedEvents) {
                fail("frame " + std::to_string(sceneFrame - 1) + " SwitchVehicleToRealPhysics calls " + events +
                     " vs " + expectedEvents);
            }
        } else if (kind == "pass") {
            // After the car's own passes: its matrix axes, the ped, the KillPedWithCar intensities.
            if (sceneFailed) {
                continue;
            }
            std::string rest;
            std::getline(in, rest);
            const auto first = rest.find(" ; ");
            const auto second = rest.find(" ; ", first + 3);
            const std::string expectedAxes = Trim(rest.substr(0, first));
            const std::string expectedPed = Trim(rest.substr(first + 3, second - first - 3));
            const std::string expectedKills = Trim(rest.substr(second + 3));
            std::ostringstream axes;
            const sa::Matrix& m = car.matrix;
            for (const float f : {m.right.x, m.right.y, m.right.z, m.forward.x, m.forward.y, m.forward.z, m.up.x,
                                  m.up.y, m.up.z}) {
                axes << Hex(f) << ' ';
            }
            if (Trim(axes.str()) != expectedAxes) {
                fail("frame " + std::to_string(sceneFrame - 1) + " car axes after its pass " +
                     FirstDifference(Trim(axes.str()), expectedAxes));
                continue;
            }
            const std::string actualPed = SerialisePed(ped);
            if (actualPed != expectedPed) {
                fail("frame " + std::to_string(sceneFrame - 1) + " ped after the car's pass " +
                     FirstDifference(actualPed, expectedPed));
                if (std::getenv("SA_PED_PHYSICS_VERBOSE")) {
                    std::cerr << "  port " << actualPed << "\n  exe  " << expectedPed << '\n';
                }
                continue;
            }
            std::string actualKills = std::to_string(kills.size());
            for (const float k : kills) {
                actualKills += ' ' + Hex(k);
            }
            if (actualKills != expectedKills) {
                fail("frame " + std::to_string(sceneFrame - 1) + " KillPedWithCar " + actualKills + " vs " +
                     expectedKills);
            }
        }
    }
    std::cout << scenes << " scenes, " << frames << " frames compared (" << touching << " ped-car contacts, " << standing
              << " frames standing on the car, " << pushed << " frames with the car moving, " << realPhysics
              << " SwitchVehicleToRealPhysics calls; the car's own pass: " << carTouches << " contacts, "
              << unsafePeds << " frames with the ped taken out of its safe position, " << killCalls
              << " KillPedWithCar calls; " << multiFrames << " frames with several peds, " << pedTouches
              << " ped-ped collision records), " << failedScenes << " scenes differ, " << unportedScenes
              << " scenes stopped at an unported response" << std::endl;
    return failedScenes == 0 && scenes > 0 && unportedScenes == 0 ? 0 : 1;
}

// --- Behaviour without data ---

sa::ColVertex Vertex(float x, float y, float z) {
    return {static_cast<std::int16_t>(std::lround(x * 128.0f)), static_cast<std::int16_t>(std::lround(y * 128.0f)),
            static_cast<std::int16_t>(std::lround(z * 128.0f))};
}

sa::ColModel BoxModel(sa::Vector3 lo, sa::Vector3 hi) {
    sa::ColModel model;
    const sa::Vector3 c[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z},
                              {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
    for (const auto& p : c) {
        model.vertices.push_back(Vertex(p.x, p.y, p.z));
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

// A floor and a car-sized box (4.6 x 1.9 x 1.4 m) as a vehicle of 1500 kg.
struct Scene {
    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    std::unique_ptr<sa::PedPhysicsWorld> physics;
    std::int32_t car{-1};
    explicit Scene(std::uint8_t status, float mass = 1500.0f) {
        physics = std::make_unique<sa::PedPhysicsWorld>(world, surfaces);
        world.AddBuilding({world.AddModel(BoxModel({-30, -30, -1}, {30, 30, 0})), {}, true});
        sa::Matrix m;
        m.position = {3.0f, 0.0f, 0.0f};
        car = world.AddVehicle({world.AddModel(BoxModel({-0.95f, -2.3f, 0.15f}, {0.95f, 2.3f, 1.4f})), m, true});
        sa::PedPhysicsVehicle v;
        v.status = status;
        v.mass = mass;
        v.turnMass = mass * 2.5f;
        v.elasticity = 0.05f;
        physics->SetVehicle(car, v);
    }
};

sa::PedPhysicsState MakePed(float x, float y, float z, float heading) {
    sa::PedPhysicsState ped;
    sa::SetRotateZOnly(ped.matrix, heading);
    ped.matrix.position = {x, y, z};
    ped.currentRotation = heading;
    return ped;
}

void Walk(Scene& scene, sa::PedPhysicsState& ped, int frames, float speed, bool moveCar = false) {
    for (int i = 0; i < frames; ++i) {
        sa::PedPhysicsFrameInput input;
        input.timeInMilliseconds = static_cast<std::uint32_t>(i * 20);
        input.rootShiftX = -std::sin(ped.currentRotation) * speed;
        input.rootShiftY = std::cos(ped.currentRotation) * speed;
        scene.physics->ProcessFrame(ped, input);
        if (moveCar) {
            MoveCar(scene.world, scene.physics->Vehicle(scene.car), scene.car, input.timeStep);
        }
    }
}

void Behaviour() {
    {
        // A parked (abandoned) car stops the walking player; the car barely moves.
        Scene scene(4);
        sa::PedPhysicsState ped = MakePed(0.0f, 0.0f, 1.0f, -1.5707964f);
        const auto& v = scene.physics->Vehicle(scene.car);
        int contact = 0;
        while (v.numEntitiesCollided == 0 && contact < 120) {
            Walk(scene, ped, 1, 0.09f);
            ++contact;
        }
        // One touch of 70 kg at walking speed against 1500 kg (the factor is 1 for an abandoned
        // car of 2000 kg or less). The car's own physics, which brakes it, does not run here.
        Check(v.moveSpeed.x > 0.0f && v.moveSpeed.x < 0.01f, "one touch hardly pushes the parked car");
        Walk(scene, ped, 120, 0.09f);
        Check(ped.matrix.position.x < 2.05f && ped.matrix.position.x > 1.2f, "a parked car stops the ped");
        Check(v.numEntitiesCollided == 1 && v.collidedEntities[0] == sa::kPedPhysicsPed, "the car records the ped");
        Check(scene.physics->unportedResponses == 0 && scene.physics->unportedSoftCollisions == 0, "no unported paths");
    }
    {
        // The same car moving towards a standing ped pushes it along.
        Scene scene(3);
        scene.physics->Vehicle(scene.car).moveSpeed = {-0.1f, 0.0f, 0.0f};
        sa::PedPhysicsState ped = MakePed(0.0f, 0.0f, 1.0f, 0.0f);
        Walk(scene, ped, 30, 0.0f, true);
        Check(ped.matrix.position.x < -0.5f, "a moving car pushes the ped");
        Check(ped.moveSpeed.x < -0.05f, "the ped takes the car's speed");
    }
    {
        // A STATUS_SIMPLE car the ped touches switches to real physics.
        Scene scene(2);
        sa::PedPhysicsState ped = MakePed(0.0f, 0.0f, 1.0f, -1.5707964f);
        Walk(scene, ped, 120, 0.09f);
        Check(scene.physics->Vehicle(scene.car).status == 3, "STATUS_SIMPLE becomes STATUS_PHYSICS");
        Check(scene.physics->vehiclesToRealPhysics.size() == 1, "SwitchVehicleToRealPhysics once");
    }
    {
        // The ped stands on the roof and is carried by the car.
        Scene scene(4);
        scene.physics->Vehicle(scene.car).contactSurfaceBrightness = 0.5f;
        sa::PedPhysicsState ped = MakePed(3.0f, 0.0f, 3.0f, 0.0f);
        Walk(scene, ped, 60, 0.0f);
        Check(ped.IsStanding() && ped.standingOnEntity == scene.car, "the ped stands on the car");
        Check(std::fabs(ped.matrix.position.z - 2.4f) < 0.01f, "the ped origin 1 m above the roof");
        Check(ped.contactSurfaceBrightness == 0.5f, "the ped takes the car's contact brightness");
    }
    {
        // The vehicle the ped jumps out of (bKnockedOffBike and m_pVehicle) does not collide
        // while the ped's spheres touch it; once clear of it the flag goes (0x5E8E89).
        Scene scene(4);
        sa::PedPhysicsState ped = MakePed(2.6f, 0.0f, 1.0f, -1.5707964f);
        ped.vehicle = scene.car;
        ped.pedFlags[1] |= 0x80000000u;
        Walk(scene, ped, 60, 0.09f);
        Check(ped.matrix.position.x > 4.5f, "the ped walks out of its own vehicle while jumping out");
        Check((ped.pedFlags[1] & 0x80000000u) == 0, "bKnockedOffBike goes once the ped is clear of the vehicle");
    }
    // --- Several peds in the world's ped lists (docs/notes/ambient-ped-physics.ru.md) ---
    const auto settle = [](Scene& scene, sa::PedPhysicsState& ped) { Walk(scene, ped, 30, 0.0f); };
    {
        // A walking ped is stopped by a standing one, which it does not move (0x5490CF).
        Scene scene(4);
        sa::PedPhysicsState walker = MakePed(-10.0f, -10.0f, 1.0f, -1.5707964f); // faces +x
        sa::PedPhysicsState other = MakePed(-7.0f, -10.0f, 1.0f, 0.0f);
        other.pedType = 4;
        other.status = 4;
        settle(scene, walker);
        settle(scene, other);
        scene.physics->PlacePed(walker);
        const std::int32_t id = scene.physics->AddPed(other);
        Check(walker.worldId == sa::kPedPhysicsPed && id == other.worldId && sa::IsPedPhysicsPed(id) &&
                  id != sa::kPedPhysicsPed,
              "the world's own ped keeps kPedPhysicsPed, an added ped gets its own id");
        Check(scene.physics->PedAt(id) == &other && scene.physics->PedAt(sa::kPedPhysicsPed) == &walker,
              "PedAt finds both peds");
        const float before = other.matrix.position.x;
        Walk(scene, walker, 150, 0.09f);
        Check(walker.matrix.position.x < -7.5f && walker.matrix.position.x > -8.2f,
              "the walking ped stops against the standing ped");
        Check(other.matrix.position.x == before && other.moveSpeed.x == 0.0f, "the standing ped is not pushed");
        bool recorded = false;
        for (std::uint8_t i = 0; i < walker.numEntitiesCollided; ++i) {
            recorded = recorded || walker.collidedEntities[i] == id;
        }
        Check(recorded, "the walking ped records the other ped");
        Check(other.numEntitiesCollided >= 1 && other.collidedEntities[0] == sa::kPedPhysicsPed,
              "the standing ped records the walker");
        Check(scene.physics->unportedResponses == 0 && scene.physics->unportedSoftCollisions == 0,
              "two peds reach no unported response");
        // CWorld::Remove: the ped leaves the lists, nothing names it any more, the way is free.
        scene.physics->RemovePed(other);
        Check(scene.physics->PedAt(id) == nullptr && !scene.physics->PedInWorld(other), "the removed ped is gone");
        Check(other.worldId == sa::kPedPhysicsPed, "a removed ped has no id of its own");
        for (const auto e : walker.collidedEntities) {
            Check(e != id, "the walker's record forgets the removed ped");
        }
        Walk(scene, walker, 100, 0.09f);
        Check(walker.matrix.position.x > -5.0f, "the walker goes on once the other ped is removed");
    }
    {
        // A ped with bPushOtherPeds moves the other one (0x548B30), which then needs its own
        // passes again (CPhysical::UnsetIsInSafePosition).
        Scene scene(4);
        sa::PedPhysicsState walker = MakePed(-10.0f, -10.0f, 1.0f, -1.5707964f);
        sa::PedPhysicsState other = MakePed(-8.5f, -10.0f, 1.0f, 0.0f);
        other.pedType = 4;
        other.status = 4;
        settle(scene, walker);
        settle(scene, other);
        scene.physics->PlacePed(walker);
        scene.physics->AddPed(other);
        bool unsafe = false;
        float pushed = 0.0f;
        for (int i = 0; i < 90; ++i) {
            // CPed::ProcessControl clears the flag each frame; the ped's tasks set it again.
            sa::PedPhysicsFrameInput step;
            step.rootShiftX = 0.09f;
            scene.physics->ProcessFrame(walker, step, [](sa::PedPhysicsState& ped, sa::PedPhysicsFrameInput&) {
                ped.pedFlags[2] |= 0x80000000u;
            });
            unsafe = unsafe || (other.entityFlags & sa::PedEntityFlag::kIsInSafePosition) == 0;
            pushed = other.moveSpeed.x > pushed ? other.moveSpeed.x : pushed;
            // The standing ped's own frame: its CPed::UpdatePosition takes the speed away again
            // (it has no animation shift), so only the push itself is checked.
            sa::PedPhysicsFrameInput input;
            scene.physics->ProcessFrame(other, input);
        }
        if (std::getenv("SA_PED_PHYSICS_VERBOSE")) {
            std::cerr << "push: walker " << walker.matrix.position.x << " flags " << Dword(walker.pedFlags[2]) << " other "
                      << other.matrix.position.x << " n " << int{walker.numEntitiesCollided} << ' '
                      << walker.collidedEntities[0] << ' ' << walker.collidedEntities[1] << std::endl;
        }
        Check(unsafe, "the pushed ped is taken out of its safe position");
        Check(pushed > 0.0f, "a ped that pushes other peds gives the standing one its speed");
    }
    {
        // Two peds in one sector's ped list, the last added at its head; each has its scan code.
        Scene scene(4);
        sa::PedPhysicsState a = MakePed(-10.0f, -10.0f, 1.0f, 0.0f), b = MakePed(-12.0f, -10.0f, 1.0f, 0.0f);
        scene.physics->PlacePed(a);
        scene.physics->AddPed(b);
        const auto& list = scene.physics->RepeatSectorPeds(sa::CollisionWorld::SectorX(-10.0f),
                                                           sa::CollisionWorld::SectorY(-10.0f));
        Check(list.size() == 2 && list.back() == b.worldId && list.front() == a.worldId,
              "CPhysical::Add puts a ped at the head of its sector's list");
        scene.physics->PedRemoveAndAdd(a);
        Check(list.size() == 2 && list.back() == a.worldId, "CPhysical::RemoveAndAdd moves a ped to the head");
        Check(scene.physics->Peds().size() == 2, "the world lists its peds");
    }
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
    std::cout << "ped vehicles behaviour ok\n";
    return 0;
}
