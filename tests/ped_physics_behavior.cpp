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

// Behaviour checks of the walking-ped physics on synthetic geometry, and with a fixture
// from tools/prepare_ped_physics_oracle.py a frame-by-frame comparison with gta_sa.exe 1.0 US
// run in Unicorn. Arguments for the comparison: fixture file, converted content folder.
namespace {

int failures = 0;

void Check(bool ok, const std::string& message) {
    if (!ok && failures++ < 40) {
        std::cerr << "FAIL: " << message << '\n';
    }
}

sa::ColVertex Vertex(float x, float y, float z) {
    return {static_cast<std::int16_t>(std::lround(x * 128.0f)), static_cast<std::int16_t>(std::lround(y * 128.0f)),
            static_cast<std::int16_t>(std::lround(z * 128.0f))};
}

// A model of quads (four corners each, counter-clockwise seen from the side they face).
struct Builder {
    sa::ColModel model;
    void Quad(const sa::Vector3& a, const sa::Vector3& b, const sa::Vector3& c, const sa::Vector3& d,
              std::uint8_t material = 0) {
        const auto base = static_cast<std::uint16_t>(model.vertices.size());
        for (const auto& p : {a, d, c, b}) {  // the game's triangles wind clockwise
            model.vertices.push_back(Vertex(p.x, p.y, p.z));
        }
        model.triangles.push_back({base, static_cast<std::uint16_t>(base + 1), static_cast<std::uint16_t>(base + 2),
                                   material, 0});
        model.triangles.push_back({base, static_cast<std::uint16_t>(base + 2), static_cast<std::uint16_t>(base + 3),
                                   material, 0});
    }
    sa::ColModel Finish() {
        sa::Vector3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
        for (const auto& v : model.vertices) {
            const auto p = v.Get();
            lo = {std::fmin(lo.x, p.x), std::fmin(lo.y, p.y), std::fmin(lo.z, p.z)};
            hi = {std::fmax(hi.x, p.x), std::fmax(hi.y, p.y), std::fmax(hi.z, p.z)};
        }
        model.boxMin = lo;
        model.boxMax = hi;
        model.sphereCentre = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2};
        const float dx = hi.x - lo.x, dy = hi.y - lo.y, dz = hi.z - lo.z;
        model.sphereRadius = std::sqrt(dx * dx + dy * dy + dz * dz) / 2 + 0.01f;
        return model;
    }
};

void Floor(Builder& b, float x0, float y0, float x1, float y1, float z, std::uint8_t material = 0) {
    b.Quad({x0, y0, z}, {x1, y0, z}, {x1, y1, z}, {x0, y1, z}, material);
}

sa::PedPhysicsState MakePed(float x, float y, float z, float heading, std::int32_t type = 0) {
    sa::PedPhysicsState ped;
    sa::SetRotateZOnly(ped.matrix, heading);
    ped.matrix.position = {x, y, z};
    ped.currentRotation = heading;
    ped.pedType = type;
    ped.status = type == 0 || type == 1 ? 0 : 4;
    return ped;
}

struct Scene {
    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    void Add(sa::ColModel model) {
        const auto index = world.AddModel(std::move(model));
        world.AddBuilding({index, sa::Matrix{}, true});
    }
};

void Run(sa::PedPhysicsWorld& physics, sa::PedPhysicsState& ped, int frames, float shiftPerFrame,
         float timeStep = 1.0f) {
    for (int i = 0; i < frames; ++i) {
        sa::PedPhysicsFrameInput input;
        input.timeStep = timeStep;
        input.timeInMilliseconds = static_cast<std::uint32_t>(i * 20);
        const float s = std::sin(ped.currentRotation), c = std::cos(ped.currentRotation);
        input.rootShiftX = -s * shiftPerFrame * timeStep;
        input.rootShiftY = c * shiftPerFrame * timeStep;
        physics.ProcessFrame(ped, input);
    }
}

void BlockedPositions() {
    // Bug 250: bTestForBlockedPositions collides with ms_colModelPed2. A wall 0.55 m in front
    // touches the arm spheres (y 0.35 / 0.5, radius 0.13) but not the body (radius 0.35).
    Scene scene;
    Builder b;
    Floor(b, -20, -20, 20, 20, 0);
    b.Quad({-2, 0.55f, 0}, {2, 0.55f, 0}, {2, 0.55f, 3}, {-2, 0.55f, 3});
    b.Quad({2, 0.55f, 0}, {-2, 0.55f, 0}, {-2, 0.55f, 3}, {2, 0.55f, 3});
    scene.Add(b.Finish());
    sa::PedPhysicsWorld physics(scene.world, scene.surfaces);
    const sa::ColModel ped2 = sa::PedPhysicsWorld::MakePedColModel2();
    Check(ped2.spheres.size() == 9 && ped2.spheres[3].surface.flag == 6 && ped2.spheres[8].surface.flag == 4 &&
              ped2.boxMax.y == std::bit_cast<float>(0x3F666666u),
          "ms_colModelPed2: nine spheres, the right arm and the midriff in front");
    auto ped = MakePed(0, 0, 1, 0);
    Run(physics, ped, 10, 0);
    Check(ped.IsStanding(), "the ped stands before the wall");
    const sa::Vector3 before = ped.matrix.position;
    constexpr std::uint32_t kArms = sa::PedFlag::kRightArmBlocked | sa::PedFlag::kLeftArmBlocked;
    Check((ped.pedFlags[2] & kArms) == 0, "no test, no blocked arms");
    sa::PedPhysicsFrameInput input;
    input.testForBlockedPositions = true;
    physics.ProcessFrame(ped, input);
    Check((ped.pedFlags[2] & kArms) == kArms, "the wall blocks both arms");
    Check((ped.pedFlags[2] & sa::PedFlag::kMidriffBlockedForJump) != 0, "the wall blocks the midriff");
    Check(ped.matrix.position.y == before.y, "the front spheres do not push the ped");
    Run(physics, ped, 1, 0);
    Check((ped.pedFlags[2] & (kArms | sa::PedFlag::kTestForBlockedPositions)) == 0,
          "the next ProcessControl clears the flags; no test without the gun task");
    // A player aiming an arm-aimed weapon meets the collision turned to the camera: facing away
    // from the wall, the camera's heading towards it blocks the arms, and the heading comes back.
    auto turned = MakePed(0, 0, 1, 3.14159265f);
    Run(physics, turned, 10, 0);
    const sa::Vector3 forward = turned.matrix.forward;
    physics.ProcessFrame(turned, input);
    Check((turned.pedFlags[2] & sa::PedFlag::kRightArmBlocked) == 0, "facing away, the arms are free");
    turned.blockedTestHeading = 0.0f;
    physics.ProcessFrame(turned, input);
    Check((turned.pedFlags[2] & sa::PedFlag::kRightArmBlocked) != 0, "the camera's heading meets the wall");
    Check(std::fabs(turned.matrix.forward.x - forward.x) < 1e-6f && std::fabs(turned.matrix.forward.y - forward.y) < 1e-6f,
          "the heading comes back after the collision");
}

void Behaviour() {
    {   // Free fall: gravity of 0.008 per step, then the air resistance factor.
        Scene scene;
        sa::PedPhysicsWorld physics(scene.world, scene.surfaces);
        auto ped = MakePed(10, 10, 50, 0);
        Run(physics, ped, 1, 0);
        const float drag = 0.008f * ped.airResistance;
        Check(ped.moveSpeed.z == static_cast<float>(-0.008 * std::pow(1.0 - drag, 1.0)), "one step of gravity");
        Check(!ped.IsStanding(), "no ground, no standing");
        Check(ped.matrix.position.z < 50.0f, "the ped falls");
    }
    {   // Landing: the ground line puts the origin 1 m above the floor.
        Scene scene;
        Builder b;
        Floor(b, -20, -20, 20, 20, 0);
        scene.Add(b.Finish());
        sa::PedPhysicsWorld physics(scene.world, scene.surfaces);
        auto ped = MakePed(1, 1, 3, 0.3f);
        Run(physics, ped, 60, 0);
        Check(ped.IsStanding(), "the ped lands");
        Check(ped.matrix.position.z == 1.0f, "origin 1 m above the floor");
        Check(ped.moveSpeed.z == 0.0f, "vertical speed cleared on the ground");
        Check(ped.groundNormal.z > 0.99f, "ground normal points up " + std::to_string(ped.groundNormal.x) + " " + std::to_string(ped.groundNormal.y) + " " + std::to_string(ped.groundNormal.z));
        Check(ped.contactEntity == 0, "the floor is the contact entity");
        // Walking: the animation shift becomes the speed.
        const float y0 = ped.matrix.position.y, x0 = ped.matrix.position.x;
        Run(physics, ped, 50, 0.05f);
        const float moved = std::hypot(ped.matrix.position.x - x0, ped.matrix.position.y - y0);
        Check(std::fabs(moved - 2.5f) < 0.05f, "50 frames at 0.05 m per frame walk 2.5 m");
        Check(ped.IsStanding() && ped.matrix.position.z == 1.0f, "walking keeps the ped on the floor");
        Check(std::fabs(ped.moveSpeed.x + std::sin(0.3f) * 0.05f) < 1e-4f, "move speed follows the shift");
        // Same distance at half the time step and twice the frames.
        auto half = MakePed(1, 1, 1, 0.3f);
        half.pedFlags[0] |= sa::PedFlag::kIsStanding;
        Run(physics, half, 10, 0);
        const float hy = half.matrix.position.y;
        Run(physics, half, 100, 0.05f, 0.5f);
        Check(std::fabs((half.matrix.position.y - hy) - 2.5f * std::cos(0.3f)) < 0.05f,
              "time step scales the walk");
    }
    {   // A wall stops the ped; HasHitWall is set while pushing into it.
        Scene scene;
        Builder b;
        Floor(b, -20, -20, 20, 20, 0);
        b.Quad({-20, 3, 0}, {-20, 3, 4}, {20, 3, 4}, {20, 3, 0});  // faces -y
        scene.Add(b.Finish());
        sa::PedPhysicsWorld physics(scene.world, scene.surfaces);
        auto ped = MakePed(0, 0, 1.2f, 0.0f);
        Run(physics, ped, 20, 0);
        bool hit = false;
        for (int i = 0; i < 120; ++i) {
            Run(physics, ped, 1, 0.08f);
            hit = hit || ped.HasHitWall();
        }
        Check(ped.matrix.position.y < 3.0f - 0.3f && ped.matrix.position.y > 2.0f, "the wall stops the ped");
        Check(hit, "the wall is reported");
        Check(ped.IsStanding(), "standing at the wall");
    }
    {   // A 0.3 m step is climbed; a 1.2 m block is not.
        for (const float height : {0.3f, 1.2f}) {
            Scene scene;
            Builder b;
            Floor(b, -20, -20, 20, 2, 0);
            Floor(b, -20, 2, 20, 20, height);
            b.Quad({-20, 2, 0}, {-20, 2, height}, {20, 2, height}, {20, 2, 0});
            scene.Add(b.Finish());
            sa::PedPhysicsWorld physics(scene.world, scene.surfaces);
            auto ped = MakePed(0, 0, 1.2f, 0.0f);
            Run(physics, ped, 20, 0);
            Run(physics, ped, 100, 0.06f);
            if (height < 1.0f) {
                Check(ped.matrix.position.y > 4.0f, "a low step is walked over");
                Check(std::fabs(ped.matrix.position.z - (1.0f + height)) < 0.01f && ped.IsStanding(),
                      "on top of the step");
            } else {
                Check(ped.matrix.position.y < 2.0f, "a high block stops the ped");
                Check(std::fabs(ped.matrix.position.z - 1.0f) < 0.01f, "still on the lower floor");
            }
        }
    }
    {   // Steep-slope surfaces make a standing ped slide; ordinary ones hold it.
        sa::SurfaceInfos steep;
        int column = -1;
        for (int i = 0; i < 29 && column < 0; ++i) {
            std::ostringstream line;
            line << "TARMAC ROAD 1.0 0.0 DEFAULT NONE";
            for (int j = 0; j < 29; ++j) {
                line << ' ' << (j == i ? 1 : 0);
            }
            line << " NONE\n";
            std::string error;
            const bool loaded = steep.LoadSurfaceInfos(line.str(), &error);
            Check(loaded, "synthetic surface record loads: " + error);
            if (loaded && steep.IsSteepSlope(1)) {  // TARMAC is surface 1
                column = i;
            }
        }
        Check(column >= 0, "a surfinfo column sets IsSteepSlope");
        for (const bool slippery : {true, false}) {
            Scene scene;
            if (slippery) {
                scene.surfaces = steep;
            }
            Builder b;
            b.Quad({-20, -20, -20}, {20, -20, 20}, {20, 20, 20}, {-20, 20, -20}, 1);  // z = x, 45 degrees
            scene.Add(b.Finish());
            sa::PedPhysicsWorld physics(scene.world, scene.surfaces);
            auto ped = MakePed(0, 0, 1.5f, 0.0f);
            Run(physics, ped, 120, 0);
            if (slippery) {
                Check(ped.matrix.position.x < -1.0f && ped.HitSteepSlope(), "the steep slope slides the ped down");
            } else {
                Check(std::fabs(ped.matrix.position.x) < 0.1f && ped.IsStanding(), "an ordinary slope holds the ped");
            }
        }
    }
    {   // Reorthogonalise keeps a rotation matrix orthonormal.
        sa::Matrix m;
        sa::SetRotateZOnly(m, 1.0f);
        m.forward.z = 0.01f;
        sa::Reorthogonalise(m);
        const float d = m.right.x * m.forward.x + m.right.y * m.forward.y + m.right.z * m.forward.z;
        Check(std::fabs(d) < 1e-6f, "reorthogonalised axes are perpendicular");
    }
}

// ---- Executable comparison ----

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

std::string Serialise(const sa::PedPhysicsState& p) {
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
    return out.str();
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

void Parse(std::istream& in, sa::PedPhysicsState& p) {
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
}

std::string Read(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

const char* kFieldNames[] = {"pos.x", "pos.y", "pos.z", "right.x", "right.y", "right.z", "forward.x", "forward.y",
    "forward.z", "up.x", "up.y", "up.z", "move.x", "move.y", "move.z", "turn.x", "turn.y", "turn.z", "fmove.x",
    "fmove.y", "fmove.z", "fturn.x", "fturn.y", "fturn.z", "elasticity", "entityFlags", "physicalFlags",
    "pedFlags0", "pedFlags1", "pedFlags2", "pedFlags3", "shift.x", "shift.y", "ground.x", "ground.y", "ground.z",
    "ceiling", "surface", "contact", "ctime", "ncollided", "c0", "c1", "c2", "c3", "c4", "c5", "damage",
    "damageEntity", "piece", "impact.x", "impact.y", "impact.z", "posn.x", "posn.y", "posn.z", "moving"};

std::string FirstDifference(const std::string& a, const std::string& b) {
    std::istringstream sa_(a), sb(b);
    std::string ta, tb;
    for (int i = 0; sa_ >> ta && sb >> tb; ++i) {
        if (ta != tb) {
            const char* name = i < static_cast<int>(std::size(kFieldNames)) ? kFieldNames[i] : "?";
            return std::string(name) + " port " + ta + " exe " + tb;
        }
    }
    return "length";
}

// ProcessFrame stage by stage, printing the state after each (SA_PED_PHYSICS_TRACE=scene:frame,
// the same as the oracle's --trace).
void TracedFrame(sa::PedPhysicsWorld& physics, sa::PedPhysicsState& ped, const sa::PedPhysicsFrameInput& input) {
    const auto safe = [&] { return (ped.entityFlags & sa::PedEntityFlag::kIsInSafePosition) != 0; };
    const auto print = [&](const char* label) {
        std::cerr << label << ": " << Serialise(ped) << '\n';
        for (int i = 0; i < 6; ++i) {
            const auto& p = physics.colPoints[static_cast<std::size_t>(i)];
            std::cerr << "   cp " << Hex(p.point.x) << ' ' << Hex(p.point.y) << ' ' << Hex(p.point.z) << ' '
                      << Hex(p.normal.x) << ' ' << Hex(p.normal.y) << ' ' << Hex(p.normal.z) << ' ' << Hex(p.depth)
                      << ' ' << int{p.surfaceA} << ' ' << int{p.pieceA} << ' ' << int{p.lightingA} << ' '
                      << int{p.surfaceB} << ' ' << int{p.pieceB} << ' ' << int{p.lightingB} << '\n';
        }
    };
    for (int y = 0; y < sa::CollisionWorld::kSectors; ++y) {
        for (int x = 0; x < sa::CollisionWorld::kSectors; ++x) {
            const auto& list = physics.World().SectorBuildings(x, y);
            if (!list.empty()) {
                std::cerr << "sector " << x << ' ' << y << ':';
                for (const auto b : list) {
                    std::cerr << ' ' << b;
                }
                std::cerr << '\n';
            }
        }
    }
    physics.ProcessControl(ped, input);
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
    std::map<std::string, std::vector<sa::ColFileEntry>> files;
    std::unique_ptr<sa::CollisionWorld> world;
    std::unique_ptr<sa::PedPhysicsWorld> physics;
    sa::PedPhysicsState ped;
    int pedType = 0, moveState = 1;
    bool sceneFailed = false;
    int scenes = 0, frames = 0, failedScenes = 0, standing = 0, walls = 0, sceneFrame = 0;
    int steep = 0, headStuck = 0, stuck = 0, ceiling = 0, stepUp = 0;
    float previousZ = 0.0f;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "scene") {
            int index = 0, count = 0;
            in >> index >> count >> pedType >> moveState;
            world = std::make_unique<sa::CollisionWorld>();
            physics = std::make_unique<sa::PedPhysicsWorld>(*world, surfaces);
            sceneFailed = false;
            sceneFrame = 0;
            ++scenes;
        } else if (kind == "building") {
            std::string file, name;
            in >> file >> name;
            auto& entries = files[file];
            if (entries.empty() && !sa::LoadCollisionFile(
                    [&] { const auto t = Read(content / "collision" / file); return std::vector<std::uint8_t>(t.begin(), t.end()); }(),
                    entries, &error)) {
                std::cerr << file << ": " << error << '\n';
                return 1;
            }
            const sa::ColModel* model = nullptr;
            for (const auto& entry : entries) {
                if (entry.name == name) {
                    model = &entry.model;
                    break;
                }
            }
            if (!model) {
                std::cerr << "missing model " << file << ' ' << name << '\n';
                return 1;
            }
            sa::Matrix m;
            m.right = V(in);
            m.forward = V(in);
            m.up = V(in);
            m.position = V(in);
            world->AddBuilding({world->AddModel(*model), m, true});
        } else if (kind == "ped") {
            ped = sa::PedPhysicsState{};
            ped.pedType = pedType;
            ped.moveState = moveState;
            ped.status = pedType == 0 || pedType == 1 ? 0 : 4;
            Parse(in, ped);
            ped.currentRotation = 0.0f;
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
            std::string equals;
            in >> equals;
            std::string expected;
            std::getline(in, expected);
            expected.erase(0, expected.find_first_not_of(' '));
            const char* trace = std::getenv("SA_PED_PHYSICS_TRACE");
            if (trace && std::to_string(scenes - 1) + ":" + std::to_string(sceneFrame) == trace) {
                TracedFrame(*physics, ped, input);
            } else {
                physics->ProcessFrame(ped, input);
            }
            ++sceneFrame;
            ++frames;
            standing += ped.IsStanding();
            walls += ped.HasHitWall();
            steep += ped.HitSteepSlope();
            headStuck += (ped.pedFlags[1] & sa::PedFlag::kHeadStuckInCollision) != 0;
            stuck += (ped.entityFlags & sa::PedEntityFlag::kIsStuck) != 0;
            ceiling += ped.ceilingZ != std::bit_cast<float>(0x47C34FFFu);
            stepUp += ped.IsStanding() && ped.matrix.position.z > previousZ + 0.05f;
            previousZ = ped.matrix.position.z;
            const auto actual = Serialise(ped);
            if (actual != expected) {
                sceneFailed = true;
                ++failedScenes;
                if (failedScenes <= 10) {
                    std::cerr << "scene " << scenes - 1 << " frame " << frames << ": "
                              << FirstDifference(actual, expected) << '\n';
                    if (std::getenv("SA_PED_PHYSICS_VERBOSE")) {
                        std::cerr << "  port " << actual << "\n  exe  " << expected << '\n';
                    }
                }
            }
        }
    }
    std::cout << scenes << " scenes, " << frames << " frames compared (" << standing << " standing, " << walls
              << " against walls, " << stepUp << " stepping up, " << steep << " on steep slopes, " << ceiling
              << " under a ceiling, " << headStuck << " head stuck, " << stuck << " stuck), " << failedScenes
              << " scenes differ\n";
    return failedScenes == 0 && scenes > 0 ? 0 : 1;
}

}

int main(int argc, char** argv) {
    if (argc == 3) {
        return Compare(argv[1], argv[2]);
    }
    Behaviour();
    BlockedPositions();
    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "ped physics behaviour ok\n";
    return 0;
}
