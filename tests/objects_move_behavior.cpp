#include "PedPhysics.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace sa::objphys {
extern void (*gTrace)(const char* what, std::int32_t self, const sa::Vector3& move, const sa::Vector3& turn,
                      std::uint32_t flags);
}

// Objects that move: behaviour checks on synthetic scenes, and with a fixture from
// tools/prepare_objects_move_oracle.py a frame-by-frame comparison with the CWorld::Process
// step of gta_sa.exe 1.0 US run in Unicorn over pieces of the player's own map (the ped,
// every object that changed and the moving list). Arguments for the comparison: fixture
// file, converted content folder.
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
                          p.aimingRotation}) {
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
}

// MoveOracle.move_state: ObjectsOracle.object_state, then the matrix, the moving speed, the
// two running averages, m_nFakePhysics, m_pEntityIgnoredCollision and the moving list node.
std::string SerialiseObject(const sa::PedPhysicsObject& o, const sa::Matrix& m) {
    std::ostringstream out;
    out << Dword(o.entityFlags) << ' ' << Dword(o.physicalFlags) << ' ' << Dword(o.objectFlags) << ' '
        << int{o.status} << ' ' << int{o.colDamageEffect};
    for (const float f : {o.moveSpeed.x, o.moveSpeed.y, o.moveSpeed.z, o.turnSpeed.x, o.turnSpeed.y, o.turnSpeed.z,
                          o.frictionMoveSpeed.x, o.frictionMoveSpeed.y, o.frictionMoveSpeed.z,
                          o.frictionTurnSpeed.x, o.frictionTurnSpeed.y, o.frictionTurnSpeed.z, o.mass, o.turnMass,
                          o.airResistance, o.elasticity, o.centreOfMass.x, o.centreOfMass.y, o.centreOfMass.z}) {
        out << ' ' << Hex(f);
    }
    out << ' ' << o.lastCollisionTime << ' ' << int{o.numEntitiesCollided};
    for (const auto e : o.collidedEntities) {
        out << ' ' << e;
    }
    out << ' ' << Hex(o.damageIntensity) << ' ' << o.damageEntity << ' ' << o.pieceType;
    for (const float f : {o.lastCollisionImpactVelocity.x, o.lastCollisionImpactVelocity.y,
                          o.lastCollisionImpactVelocity.z, o.lastCollisionPosn.x, o.lastCollisionPosn.y,
                          o.lastCollisionPosn.z, o.doorStartAngle}) {
        out << ' ' << Hex(f);
    }
    out << " 0";  // ObjectsOracle's AddToMovingList record, unused here
    for (const float f : {m.position.x, m.position.y, m.position.z, m.right.x, m.right.y, m.right.z, m.forward.x,
                          m.forward.y, m.forward.z, m.up.x, m.up.y, m.up.z, o.movingSpeed, o.averageMoveSpeed.x,
                          o.averageMoveSpeed.y, o.averageMoveSpeed.z, o.averageTurnSpeed.x, o.averageTurnSpeed.y,
                          o.averageTurnSpeed.z}) {
        out << ' ' << Hex(f);
    }
    out << ' ' << int{o.fakePhysics} << ' ' << o.entityIgnoredCollision << ' ' << int{o.inMovingList};
    return out.str();
}

std::string SerialiseDamage(const sa::PedObjectDamage& d) {
    std::ostringstream out;
    out << d.entity << ' ' << Hex(d.intensity);
    for (const float f : {d.point.x, d.point.y, d.point.z, d.direction.x, d.direction.y, d.direction.z}) {
        out << ' ' << Hex(f);
    }
    out << ' ' << int{d.weapon};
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

std::vector<std::string> Items(const std::string& section) {
    std::vector<std::string> items;
    std::size_t at = section.find('|');
    while (at != std::string::npos) {
        const std::size_t next = section.find('|', at + 1);
        items.push_back(Trim(section.substr(at + 1, next == std::string::npos ? std::string::npos : next - at - 1)));
        at = next;
    }
    return items;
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

struct Library {
    std::filesystem::path content;
    std::map<std::string, std::vector<sa::ColFileEntry>> files;
    const sa::ColModel* Find(const std::string& file, const std::string& name) {
        auto& entries = files[file];
        std::string error;
        if (entries.empty()) {
            const auto text = Read(content / "collision" / file);
            if (!sa::LoadCollisionFile(std::vector<std::uint8_t>(text.begin(), text.end()), entries, &error)) {
                std::cerr << file << ": " << error << '\n';
                return nullptr;
            }
        }
        for (const auto& entry : entries) {
            if (entry.name == name) {
                return &entry.model;
            }
        }
        return nullptr;
    }
};

sa::Matrix ReadMatrix(std::istream& in) {
    sa::Matrix m;
    m.right = V(in);
    m.forward = V(in);
    m.up = V(in);
    m.position = V(in);
    return m;
}

int Compare(const char* fixturePath, const std::filesystem::path& content) {
    sa::SurfaceInfos surfaces;
    std::string error;
    if (!surfaces.LoadAdhesiveLimits(Read(content / "data" / "surface.dat"), &error) ||
        !surfaces.LoadSurfaceInfos(Read(content / "data" / "surfinfo.dat"), &error)) {
        std::cerr << "surfaces: " << error << '\n';
        return 1;
    }
    std::ifstream fixture(fixturePath);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    Library library{content, {}};
    std::unique_ptr<sa::CollisionWorld> world;
    std::unique_ptr<sa::PedPhysicsWorld> physics;
    sa::PedPhysicsState ped;
    std::map<std::int32_t, std::string> initial;
    std::string kind;
    int pedType = 0, moveState = 1;
    bool sceneFailed = false, placed = false;
    int scenes = 0, frames = 0, failedScenes = 0, objectsMade = 0, objectsDiffer = 0, sceneFrame = 0;
    int movingFrames = 0, damageCalls = 0, maxMoving = 0, unported = 0;
    std::map<std::string, int> framesByKind;
    std::string line;
    const auto fail = [&](const std::string& message) {
        sceneFailed = true;
        ++failedScenes;
        if (failedScenes <= 12) {
            std::cerr << "scene " << scenes - 1 << " (" << kind << "): " << message << '\n';
        }
    };
    const char* verbose = std::getenv("SA_OBJECTS_MOVE_VERBOSE");
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string what;
        in >> what;
        if (what == "scene") {
            int index = 0, count = 0;
            in >> index >> count >> pedType >> moveState >> kind;
            world = std::make_unique<sa::CollisionWorld>();
            physics = std::make_unique<sa::PedPhysicsWorld>(*world, surfaces);
            initial.clear();
            sceneFailed = false;
            placed = false;
            sceneFrame = 0;
            ++scenes;
        } else if (what == "building" || what == "object") {
            std::string file, name;
            int modelId = -1, uses = 1;
            in >> file >> name;
            if (what == "object") {
                in >> modelId;
            }
            in >> uses;
            const sa::Matrix m = ReadMatrix(in);
            bool door = false;
            if (const auto at = name.find("#door"); at != std::string::npos) {
                name.resize(at);
                door = true;
            }
            const sa::ColModel* found = library.Find(file, name);
            if (!found) {
                std::cerr << "missing model " << file << ' ' << name << '\n';
                return 1;
            }
            sa::ColModel model = *found;
            if (door) {
                model.spheres.clear();  // CObject::Init (0x59F944) for a door
            }
            const sa::CollisionWorld::Building entity{world->AddModel(model), m, uses != 0};
            if (what == "building") {
                world->AddBuilding(entity);
                continue;
            }
            const std::int32_t index = world->AddObject(entity);
            world->RemoveAndAddObject(index);  // CPhysical::Add uses the bounding sphere
            std::string word;
            in >> word;
            sa::PedObjectInfo info;
            info.mass = F(in);
            info.turnMass = F(in);
            info.airResistance = F(in);
            info.elasticity = F(in);
            info.buoyancy = F(in);
            info.uprootLimit = F(in);
            info.colDamageMultiplier = F(in);
            int effect = 0, special = 0, camera = 0, explosion = 0;
            in >> effect >> special >> camera >> explosion;
            info.colDamageEffect = static_cast<std::uint8_t>(effect);
            info.specialColResponseCase = static_cast<std::uint8_t>(special);
            info.cameraAvoid = static_cast<std::uint8_t>(camera);
            info.causesExplosion = static_cast<std::uint8_t>(explosion);
            in >> word;
            std::string expected;
            std::getline(in, expected);
            expected = Trim(expected);
            sa::PedPhysicsObject object = sa::MakePedPhysicsObject(modelId, &info, model, false, special == 1);
            if (!uses) {
                object.entityFlags &= ~sa::PedEntityFlag::kUsesCollision;
            }
            ++objectsMade;
            const std::string made = SerialiseObject(object, m);
            if (made != expected) {
                ++objectsDiffer;
                if (objectsDiffer <= 5) {
                    std::cerr << "SetObjectData " << name << ": " << FirstDifference(made, expected) << '\n';
                }
            }
            physics->SetObject(index, object);
            initial[index] = made;
        } else if (what == "ped") {
            ped = sa::PedPhysicsState{};
            ped.pedType = pedType;
            ped.moveState = moveState;
            ped.status = pedType == 0 || pedType == 1 ? 0 : 4;
            ParsePed(in, ped);
        } else if (what == "drop") {
            if (!placed) {
                physics->PlacePed(ped);
                placed = true;
            }
            std::int32_t entity = -1;
            in >> entity;
            const float lift = F(in);
            auto& matrix = world->MutableMatrix(entity);
            matrix.position.z = matrix.position.z + lift;
            auto& object = physics->Object(entity);
            object.entityFlags &= ~sa::PedEntityFlag::kIsStatic;
            object.moveSpeed = V(in);
            object.turnSpeed = V(in);
            physics->AddToMovingList(entity);
            initial[entity] = SerialiseObject(object, matrix);
        } else if (what == "step") {
            if (!placed) {
                physics->PlacePed(ped);
                placed = true;
            }
            if (sceneFailed) {
                continue;
            }
            sa::PedPhysicsFrameInput input;
            input.timeStep = F(in);
            in >> input.timeInMilliseconds;
            input.rootShiftX = F(in);
            input.rootShiftY = F(in);
            ped.currentRotation = F(in);
            in >> input.checkColAboveHead >> input.fallenDown;
            std::string equals, rest;
            in >> equals;
            std::getline(in, rest);
            const auto first = rest.find(" ; ");
            const auto second = rest.find(" ; ", first + 3);
            const auto third = rest.find(" ; ", second + 3);
            const std::string expectedPed = Trim(rest.substr(0, first));
            const auto expectedObjects = Items(rest.substr(first + 3, second - first - 3));
            const auto expectedDamage = Items(rest.substr(second + 3, third - second - 3));
            const std::string expectedList = Trim(rest.substr(third + 3));
            physics->objectDamage.clear();
            const std::uint32_t unportedBefore = physics->unportedResponses + physics->unportedSoftCollisions;
            const char* trace = std::getenv("SA_OBJECTS_MOVE_TRACE");
            if (trace && std::to_string(scenes - 1) + ":" + std::to_string(sceneFrame) == trace) {
                sa::objphys::gTrace = [](const char* what, std::int32_t self, const sa::Vector3& m, const sa::Vector3& t,
                                          std::uint32_t flags) {
                    std::cout << what << ' ' << self;
                    for (const float f : {m.x, m.y, m.z, t.x, t.y, t.z}) {
                        std::cout << ' ' << Hex(f);
                    }
                    std::cout << ' ' << Dword(flags) << std::endl;
                };
            }
            physics->ProcessWorldFrame(ped, input);
            sa::objphys::gTrace = nullptr;
            ++sceneFrame;
            if (physics->unportedResponses + physics->unportedSoftCollisions != unportedBefore) {
                ++unported;
                fail("frame " + std::to_string(sceneFrame - 1) + " reached an unported response");
                continue;
            }
            ++frames;
            ++framesByKind[kind];
            const std::string actualPed = SerialisePed(ped);
            if (actualPed != expectedPed) {
                fail("frame " + std::to_string(sceneFrame - 1) + " ped " + FirstDifference(actualPed, expectedPed));
                if (verbose) {
                    std::cerr << "  port " << actualPed << "\n  exe  " << expectedPed << '\n';
                }
                continue;
            }
            std::vector<std::string> actualObjects;
            for (const auto& [entity, before] : initial) {
                const std::string now = SerialiseObject(physics->Object(entity), world->BuildingAt(entity).matrix);
                if (now != before) {
                    actualObjects.push_back(std::to_string(entity) + ' ' + now);
                }
            }
            if (actualObjects != expectedObjects) {
                std::string detail = std::to_string(actualObjects.size()) + " vs " + std::to_string(expectedObjects.size());
                for (std::size_t i = 0; i < actualObjects.size() && i < expectedObjects.size(); ++i) {
                    if (actualObjects[i] != expectedObjects[i]) {
                        detail += ": " + FirstDifference(actualObjects[i], expectedObjects[i]);
                        if (verbose) {
                            detail += "\n  port " + actualObjects[i] + "\n  exe  " + expectedObjects[i];
                        }
                        break;
                    }
                }
                fail("frame " + std::to_string(sceneFrame - 1) + " objects " + detail);
                continue;
            }
            std::vector<std::string> actualDamage;
            for (const auto& d : physics->objectDamage) {
                actualDamage.push_back(SerialiseDamage(d));
            }
            damageCalls += static_cast<int>(actualDamage.size());
            if (actualDamage != expectedDamage) {
                fail("frame " + std::to_string(sceneFrame - 1) + " ObjectDamage calls differ");
                continue;
            }
            std::string list;
            for (const auto id : physics->MovingList()) {
                list += (list.empty() ? "" : " ") + std::to_string(id);
            }
            if (list != expectedList) {
                fail("frame " + std::to_string(sceneFrame - 1) + " moving list port [" + list + "] exe [" +
                     expectedList + "]");
                continue;
            }
            const int moving = static_cast<int>(physics->MovingList().size()) - 1;
            movingFrames += moving > 0;
            maxMoving = std::max(maxMoving, moving);
        }
    }
    std::cout << scenes << " scenes, " << frames << " frames compared (" << movingFrames
              << " with moving objects, at most " << maxMoving << " at once, " << damageCalls
              << " ObjectDamage calls; by scene kind:";
    for (const auto& [k, n] : framesByKind) {
        std::cout << ' ' << k << ' ' << n;
    }
    std::cout << "), " << objectsMade << " objects made, " << objectsDiffer << " differ from SetObjectData, "
              << failedScenes << " scenes differ (" << unported << " at an unported response)" << std::endl;
    return failedScenes == 0 && objectsDiffer == 0 && scenes > 0 ? 0 : 1;
}

// ---- Behaviour on synthetic geometry ----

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

// A box object as the game builds them: triangles for what hits it and spheres (here one
// in each corner) for what it hits.
sa::ColModel SphereBoxModel(sa::Vector3 lo, sa::Vector3 hi) {
    sa::ColModel model = BoxModel(lo, hi);
    const float r = std::min({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z}) * 0.25f;
    for (const float x : {lo.x + r, hi.x - r}) {
        for (const float y : {lo.y + r, hi.y - r}) {
            for (const float z : {lo.z + r, hi.z - r}) {
                model.spheres.push_back({{x, y, z}, r, {0, 0, 0, 0}});
            }
        }
    }
    return model;
}

struct Scene {
    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    std::unique_ptr<sa::PedPhysicsWorld> physics;
    sa::PedPhysicsState ped;
    Scene() {
        physics = std::make_unique<sa::PedPhysicsWorld>(world, surfaces);
        world.AddBuilding({world.AddModel(BoxModel({-30, -30, -1}, {30, 30, 0})), {}, true});
        sa::SetRotateZOnly(ped.matrix, 0.0f);
        ped.matrix.position = {-20.0f, -20.0f, 1.0f};
    }
    std::int32_t Add(const sa::PedObjectInfo& info, sa::Vector3 lo, sa::Vector3 hi, sa::Vector3 at, bool spheres = true) {
        const sa::ColModel model = spheres ? SphereBoxModel(lo, hi) : BoxModel(lo, hi);
        sa::Matrix m;
        m.position = at;
        const std::int32_t e = world.AddObject({world.AddModel(model), m, true});
        world.RemoveAndAddObject(e);
        physics->SetObject(e, sa::MakePedPhysicsObject(2000, &info, model));
        return e;
    }
    void Run(int frames, float speed = 0.0f) {
        for (int i = 0; i < frames; ++i) {
            sa::PedPhysicsFrameInput input;
            input.timeInMilliseconds = static_cast<std::uint32_t>(i * 20);
            input.rootShiftX = -std::sin(ped.currentRotation) * speed;
            input.rootShiftY = std::cos(ped.currentRotation) * speed;
            physics->ProcessWorldFrame(ped, input);
        }
    }
};

sa::PedObjectInfo Light(float mass) {
    sa::PedObjectInfo info;
    info.mass = mass;
    info.turnMass = mass;
    info.airResistance = 0.99f;
    info.elasticity = 0.1f;
    return info;
}

void Behaviour() {
    // A box dropped from 2 m falls, lands on the floor, comes to rest and leaves the moving list.
    {
        Scene scene;
        const std::int32_t box = scene.Add(Light(20.0f), {-0.4f, -0.4f, -0.4f}, {0.4f, 0.4f, 0.4f}, {0, 0, 2.4f});
        auto& o = scene.physics->Object(box);
        o.entityFlags &= ~sa::PedEntityFlag::kIsStatic;
        scene.physics->AddToMovingList(box);
        scene.Run(1);
        Check(scene.physics->MovingList().size() == 2 && scene.physics->MovingList().front() == box,
              "the dropped box heads the moving list, the ped follows");
        Check(scene.physics->ObjectMatrix(box).position.z < 2.4f, "the box falls");
        scene.Run(300);
        const float z = scene.physics->ObjectMatrix(box).position.z;
        Check(z > 0.3f && z < 0.5f, "the box lies on the floor (z " + std::to_string(z) + ")");
        Check((o.entityFlags & sa::PedEntityFlag::kIsStatic) != 0, "the box comes to rest");
        Check(!o.inMovingList && scene.physics->MovingList().size() == 1, "a resting box leaves the moving list");
    }
    // The ped walks into a light box: it is uprooted, slides and stops.
    {
        Scene scene;
        const std::int32_t box = scene.Add(Light(10.0f), {-0.3f, -0.3f, 0.0f}, {0.3f, 0.3f, 0.6f}, {0, 1.5f, 0.0f});
        scene.ped.matrix.position = {0.0f, 0.0f, 1.0f};
        scene.Run(30, 0.12f);
        const auto& o = scene.physics->Object(box);
        Check((o.entityFlags & sa::PedEntityFlag::kIsStatic) == 0 || scene.physics->ObjectMatrix(box).position.y > 1.5f,
              "the box is pushed");
        Check(scene.physics->ObjectMatrix(box).position.y > 1.5f, "the box moves away from the ped");
        scene.Run(400, 0.0f);
        Check((o.entityFlags & sa::PedEntityFlag::kIsStatic) != 0, "the pushed box comes to rest");
    }
    // A swing door pushed open swings back to its start angle and goes static again.
    {
        Scene scene;
        sa::PedObjectInfo info = Light(100.0f);
        info.specialColResponseCase = 6;
        const std::int32_t door =
            scene.Add(info, {0.0f, -0.05f, 0.0f}, {1.2f, 0.05f, 2.0f}, {-0.6f, 1.2f, 0.0f}, false);
        auto& o = scene.physics->Object(door);
        Check((o.physicalFlags & sa::PedPhysicalFlag::kDisableMoveForce) != 0, "a swing door has bDisableMoveForce");
        scene.ped.matrix.position = {0.0f, 0.0f, 1.0f};
        scene.Run(40, 0.12f);
        const float angle = std::atan2(-scene.physics->ObjectMatrix(door).forward.x,
                                       scene.physics->ObjectMatrix(door).forward.y);
        Check(o.doorStartAngle > -1000.0f, "the door records its start angle");
        Check(std::fabs(angle) > 0.05f, "the door swings open");
        scene.ped.matrix.position = {-10.0f, -10.0f, 1.0f};
        scene.Run(600, 0.0f);
        const float back = std::atan2(-scene.physics->ObjectMatrix(door).forward.x,
                                      scene.physics->ObjectMatrix(door).forward.y);
        Check(std::fabs(back - o.doorStartAngle) < 0.02f, "the door swings back");
        Check((o.entityFlags & sa::PedEntityFlag::kIsStatic) != 0, "the closed door is static again");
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
    std::cout << "objects move behaviour ok\n";
    return 0;
}
