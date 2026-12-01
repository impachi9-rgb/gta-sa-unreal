#include "PedPhysics.h"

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

// The walking ped against CObjects: behaviour checks on synthetic objects, and with a
// fixture from tools/prepare_ped_objects_oracle.py a frame-by-frame comparison with
// gta_sa.exe 1.0 US run in Unicorn over pieces of the player's own map. Arguments for the
// comparison: fixture file, converted content folder.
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

// The ped state in the oracle's order (prepare_ped_physics_oracle.py STATE_FIELDS, then the
// object stand: entity, offset, current and aiming rotation).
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

// The object state in ObjectsOracle.object_state's order.
std::string SerialiseObject(const sa::PedPhysicsObject& o) {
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
    out << ' ' << int{o.inMovingList};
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

// "n | a | b" -> {a, b}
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

// ProcessFrame stage by stage, printing the ped after each (SA_PED_OBJECTS_TRACE=scene:frame,
// the same as the oracle's --trace).
void TracedFrame(sa::PedPhysicsWorld& physics, sa::PedPhysicsState& ped, const sa::PedPhysicsFrameInput& input) {
    const auto safe = [&] { return (ped.entityFlags & sa::PedEntityFlag::kIsInSafePosition) != 0; };
    const auto print = [&](const char* label) {
        std::cerr << label << ": " << SerialisePed(ped) << '\n';
        for (int i = 0; i < 6; ++i) {
            const auto& p = physics.colPoints[static_cast<std::size_t>(i)];
            std::cerr << "   cp " << Hex(p.point.x) << ' ' << Hex(p.point.y) << ' ' << Hex(p.point.z) << ' '
                      << Hex(p.normal.x) << ' ' << Hex(p.normal.y) << ' ' << Hex(p.normal.z) << ' ' << Hex(p.depth)
                      << ' ' << int{p.surfaceA} << ' ' << int{p.pieceA} << ' ' << int{p.lightingA} << ' '
                      << int{p.surfaceB} << ' ' << int{p.pieceB} << ' ' << int{p.lightingB} << '\n';
        }
    };
    physics.ProcessControl(ped, input);
    if ((ped.entityFlags & sa::PedEntityFlag::kWasPostponed) != 0) {
        physics.forceProcessControl = true;
        physics.ProcessControl(ped, input);
        physics.forceProcessControl = false;
    }
    print("control");
    physics.noMoreCollisionTorque = false;
    if (!safe()) {
        physics.ProcessCollision(ped);
        print("collision");
    }
    physics.noMoreCollisionTorque = true;
    for (int i = 0; i < 4; ++i) {
        if (!safe()) {
            physics.ProcessCollision(ped);
            print("collision");
        }
    }
    if (!safe()) {
        ped.entityFlags |= sa::PedEntityFlag::kIsStuck;
        physics.ProcessCollision(ped);
        print("stuck collision");
        if (!safe()) {
            ped.entityFlags |= sa::PedEntityFlag::kIsStuck;
        }
    }
    physics.secondShift = false;
    if (!safe()) {
        physics.ProcessShift(ped);
        print("shift");
        if (!safe()) {
            ped.entityFlags |= sa::PedEntityFlag::kIsStuck;
        }
    }
    physics.secondShift = true;
    if (!safe()) {
        physics.ProcessShift(ped);
        print("second shift");
        if (!safe()) {
            ped.entityFlags |= sa::PedEntityFlag::kIsStuck;
            std::cerr << "(stuck damping not traced)\n";
        }
    }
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
    int pedType = 0, moveState = 1;
    bool sceneFailed = false;
    int scenes = 0, frames = 0, failedScenes = 0, objectsMade = 0, objectsDiffer = 0, sceneFrame = 0;
    int standingOn = 0, changedFrames = 0, damageCalls = 0, objectContacts = 0, unportedScenes = 0;
    std::string line;
    const auto fail = [&](const std::string& message) {
        sceneFailed = true;
        ++failedScenes;
        if (failedScenes <= 10) {
            std::cerr << "scene " << scenes - 1 << ": " << message << '\n';
        }
    };
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "scene") {
            int index = 0, count = 0;
            in >> index >> count >> pedType >> moveState;
            world = std::make_unique<sa::CollisionWorld>();
            physics = std::make_unique<sa::PedPhysicsWorld>(*world, surfaces);
            initial.clear();
            sceneFailed = false;
            sceneFrame = 0;
            ++scenes;
        } else if (kind == "building" || kind == "object") {
            std::string file, name;
            int modelId = -1, uses = 1;
            in >> file >> name;
            if (kind == "object") {
                in >> modelId;
            }
            in >> uses;
            const sa::Matrix m = ReadMatrix(in);
            const sa::ColModel* model = library.Find(file, name);
            if (!model) {
                std::cerr << "missing model " << file << ' ' << name << '\n';
                return 1;
            }
            const sa::CollisionWorld::Building placed{world->AddModel(*model), m, uses != 0};
            if (kind == "building") {
                world->AddBuilding(placed);
                continue;
            }
            const std::int32_t entity = world->AddObject(placed);
            std::string word;
            in >> word;  // info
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
            in >> word;  // state
            std::string expected;
            std::getline(in, expected);
            expected = Trim(expected);
            // What the host does for an object from object.dat (docs/notes/ped-objects.ru.md).
            sa::PedPhysicsObject object = sa::MakePedPhysicsObject(modelId, &info, *model);
            if (!uses) {
                object.entityFlags &= ~sa::PedEntityFlag::kUsesCollision;
            }
            ++objectsMade;
            const std::string made = SerialiseObject(object);
            if (made != expected) {
                ++objectsDiffer;
                if (objectsDiffer <= 5) {
                    std::cerr << "SetObjectData " << name << ": " << FirstDifference(made, expected) << '\n';
                }
            }
            physics->SetObject(entity, object);
            initial[entity] = made;
        } else if (kind == "dyn") {
            // An object that is still settling: static or not, with a small speed.
            std::int32_t entity = -1;
            int still = 1;
            in >> entity >> still;
            auto& object = physics->Object(entity);
            object.entityFlags = (object.entityFlags & ~sa::PedEntityFlag::kIsStatic) |
                (still ? sa::PedEntityFlag::kIsStatic : 0u);
            object.moveSpeed = V(in);
            object.turnSpeed = V(in);
            initial[entity] = SerialiseObject(object);
        } else if (kind == "ped") {
            ped = sa::PedPhysicsState{};
            ped.pedType = pedType;
            ped.moveState = moveState;
            ped.status = pedType == 0 || pedType == 1 ? 0 : 4;
            ParsePed(in, ped);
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
            in >> input.checkColAboveHead >> input.fallenDown;
            std::string equals, rest;
            in >> equals;
            std::getline(in, rest);
            const auto first = rest.find(" ; ");
            const auto second = rest.find(" ; ", first + 3);
            const std::string expectedPed = Trim(rest.substr(0, first));
            const auto expectedObjects = Items(rest.substr(first + 3, second - first - 3));
            const auto expectedDamage = Items(rest.substr(second + 3));
            physics->objectDamage.clear();
            const std::uint32_t unportedBefore = physics->unportedResponses + physics->unportedSoftCollisions;
            const char* trace = std::getenv("SA_PED_OBJECTS_TRACE");
            if (trace && std::to_string(scenes - 1) + ":" + std::to_string(sceneFrame) == trace) {
                TracedFrame(*physics, ped, input);
            } else {
                physics->ProcessFrame(ped, input);
            }
            ++sceneFrame;
            if (physics->unportedResponses + physics->unportedSoftCollisions != unportedBefore) {
                // The exe takes a response that is not ported (ApplySoftCollision): the scene
                // is compared up to here only.
                sceneFailed = true;
                ++unportedScenes;
                continue;
            }
            ++frames;
            standingOn += ped.standingOnEntity >= 0;
            objectContacts += ped.contactEntity >= 0 && world->KindAt(ped.contactEntity) ==
                sa::CollisionWorld::EntityKind::Object;
            const std::string actualPed = SerialisePed(ped);
            if (actualPed != expectedPed) {
                fail("frame " + std::to_string(sceneFrame - 1) + " ped " + FirstDifference(actualPed, expectedPed));
                if (std::getenv("SA_PED_PHYSICS_VERBOSE")) {
                    std::cerr << "  port " << actualPed << "\n  exe  " << expectedPed << '\n';
                }
                continue;
            }
            std::vector<std::string> actualObjects;
            for (const auto& [entity, before] : initial) {
                const std::string now = SerialiseObject(physics->Object(entity));
                if (now != before) {
                    actualObjects.push_back(std::to_string(entity) + ' ' + now);
                }
            }
            changedFrames += !actualObjects.empty();
            if (actualObjects != expectedObjects) {
                std::string detail = std::to_string(actualObjects.size()) + " vs " + std::to_string(expectedObjects.size());
                if (!actualObjects.empty() && !expectedObjects.empty()) {
                    detail += ": " + FirstDifference(actualObjects[0], expectedObjects[0]);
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
            }
        }
    }
    std::cout << scenes << " scenes, " << frames << " frames compared (" << standingOn << " standing on objects, "
              << objectContacts << " in contact with objects, " << changedFrames << " with changed objects, "
              << damageCalls << " ObjectDamage calls), " << objectsMade << " objects made, " << objectsDiffer
              << " differ from SetObjectData, " << failedScenes << " scenes differ, " << unportedScenes
              << " scenes stopped at an unported response" << std::endl;
    return failedScenes == 0 && objectsDiffer == 0 && scenes > 0 ? 0 : 1;
}

// ---- Behaviour on synthetic geometry ----

sa::ColVertex Vertex(float x, float y, float z) {
    return {static_cast<std::int16_t>(std::lround(x * 128.0f)), static_cast<std::int16_t>(std::lround(y * 128.0f)),
            static_cast<std::int16_t>(std::lround(z * 128.0f))};
}

// An axis-aligned box of 12 triangles wound like the game's (outward normals).
sa::ColModel BoxModel(sa::Vector3 lo, sa::Vector3 hi) {
    sa::ColModel model;
    const sa::Vector3 c[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z},
                              {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
    for (const auto& p : c) {
        model.vertices.push_back(Vertex(p.x, p.y, p.z));
    }
    // Quads counter-clockwise seen from outside; the game's triangles wind clockwise.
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

struct Scene {
    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    std::unique_ptr<sa::PedPhysicsWorld> physics;
    std::int32_t object{-1};
    Scene(const sa::PedObjectInfo* info, sa::Vector3 lo, sa::Vector3 hi) {
        physics = std::make_unique<sa::PedPhysicsWorld>(world, surfaces);
        sa::CollisionWorld::Building floor{world.AddModel(BoxModel({-20, -20, -1}, {20, 20, 0})), {}, true};
        world.AddBuilding(floor);
        const sa::ColModel model = BoxModel(lo, hi);
        object = world.AddObject({world.AddModel(model), {}, true});
        physics->SetObject(object, sa::MakePedPhysicsObject(2000, info, model));
    }
};

sa::PedPhysicsState MakePed(float x, float y, float z, float heading) {
    sa::PedPhysicsState ped;
    sa::SetRotateZOnly(ped.matrix, heading);
    ped.matrix.position = {x, y, z};
    ped.currentRotation = heading;
    return ped;
}

void Walk(Scene& scene, sa::PedPhysicsState& ped, int frames, float speed) {
    for (int i = 0; i < frames; ++i) {
        sa::PedPhysicsFrameInput input;
        input.timeInMilliseconds = static_cast<std::uint32_t>(i * 20);
        input.rootShiftX = -std::sin(ped.currentRotation) * speed;
        input.rootShiftY = std::cos(ped.currentRotation) * speed;
        scene.physics->ProcessFrame(ped, input);
    }
}

void Behaviour() {
    // A fixed object (no object.dat row) stops a walking ped like a wall.
    {
        Scene scene(nullptr, {2, -1, 0}, {3, 1, 2});
        sa::PedPhysicsState ped = MakePed(0, 0, 1.0f, -1.5707964f);
        Walk(scene, ped, 120, 0.09f);
        Check(ped.matrix.position.x < 2.0f && ped.matrix.position.x > 1.2f, "fixed object stops the ped");
        Check((scene.physics->Object(scene.object).entityFlags & sa::PedEntityFlag::kIsStatic) != 0,
              "fixed object stays static");
        Check(scene.physics->unportedResponses == 0 && scene.physics->unportedSoftCollisions == 0, "no unported paths");
    }
    // A bin with an uproot limit standing still is unable to move: the building response.
    {
        sa::PedObjectInfo bin;
        bin.mass = 100.0f;
        bin.turnMass = 100.0f;
        bin.uprootLimit = 50.0f;
        Scene scene(&bin, {2, -0.5f, 0}, {3, 0.5f, 1.2f});
        sa::PedPhysicsState ped = MakePed(0, 0, 1.0f, -1.5707964f);
        Walk(scene, ped, 120, 0.09f);
        Check(ped.matrix.position.x < 2.0f, "uproot-limited object stops the ped");
        const auto& object = scene.physics->Object(scene.object);
        Check((object.entityFlags & sa::PedEntityFlag::kIsStatic) != 0, "uproot-limited object stays static");
        Check(object.moveSpeed.x == 0.0f, "uproot-limited object keeps still");
    }
    // A box without an uproot limit is uprooted and pushed.
    {
        sa::PedObjectInfo box;
        box.mass = 10.0f;
        box.turnMass = 10.0f;
        box.elasticity = 0.1f;
        Scene scene(&box, {2, -0.5f, 0}, {2.6f, 0.5f, 0.6f});
        sa::PedPhysicsState ped = MakePed(0, 0, 1.0f, -1.5707964f);
        Walk(scene, ped, 60, 0.09f);
        const auto& object = scene.physics->Object(scene.object);
        Check((object.entityFlags & sa::PedEntityFlag::kIsStatic) == 0, "light box is uprooted");
        Check(object.inMovingList, "uprooted box joins the moving list");
        Check(object.moveSpeed.x > 0.0f, "uprooted box is pushed away from the ped");
        Check(scene.physics->propertyDamage == 1, "uprooting counts as property damage once");
    }
    // A ped standing on a fixed object records it and stays on top.
    {
        Scene scene(nullptr, {-1, -1, 0}, {1, 1, 1});
        sa::PedPhysicsState ped = MakePed(0, 0, 2.5f, 0.0f);
        Walk(scene, ped, 60, 0.0f);
        Check(ped.IsStanding() && ped.standingOnEntity == scene.object, "ped stands on the object");
        Check(std::fabs(ped.matrix.position.z - 2.0f) < 0.01f, "ped origin 1 m above the object top");
        Check(std::fabs(ped.standingOnOffset.z - 1.0f) < 0.01f, "offset from the object's position");
        // Walking off: the change of speed per step is limited while on the object.
        sa::PedPhysicsFrameInput input;
        input.rootShiftY = 0.25f;
        scene.physics->ProcessFrame(ped, input);
        Check(ped.moveSpeed.y <= 0.0101f, "speed change limited to 0.01 per step on an object");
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
    std::cout << "ped objects behaviour ok\n";
    return 0;
}
