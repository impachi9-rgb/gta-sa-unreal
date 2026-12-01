#include "PedPhysics.h"
#include "PlayerControl.h"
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

// Behaviour checks of the bike physics (CBike) on synthetic geometry, and with a fixture from
// tools/prepare_bike_oracle.py a frame-by-frame comparison with gta_sa.exe 1.0 US run in Unicorn.
// Arguments for the comparison: fixture file, converted content folder.
namespace {

int failures = 0;

void Check(bool ok, const std::string& message) {
    if (!ok && failures++ < 40) {
        std::cerr << "FAIL: " << message << '\n';
    }
}

const char* kHandling =
    "BIKE 500.0 161.7 4.0 0.0 0.05 -0.09 103 1.6 0.9 0.48 5 190.0 50.0 5.0 R P 15.0 0.50 0 35.0 "
    "0.85 0.15 0.0 0.15 -0.16 0.5 0.0 0.0 0.15 10000 1002000 0 1 1 4\n"
    "! BIKE 0.35 0.15 0.34 0.10 45.0 38.0 0.93 0.70 0.5 0.1 35.0 -40.0 -0.009 0.7 0.6\n";

struct Scene {
    sa::CollisionWorld world;
    sa::SurfaceInfos surfaces;
    Scene() {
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

sa::BikeModelSetup TestBike() {
    sa::BikeModelSetup model;
    auto& col = model.collision;
    for (const float y : {-0.6f, 0.0f, 0.6f}) {
        col.spheres.push_back({{0.0f, y, 0.2f}, 0.3f, {63, 0, 0xFF, 0}});
    }
    col.boxMin = {-0.35f, -1.2f, -0.35f};
    col.boxMax = {0.35f, 0.95f, 0.85f};
    col.sphereCentre = {0.0f, -0.1f, 0.25f};
    col.sphereRadius = 1.05f;
    model.wheelFront = {0.0f, 0.75f, -0.15f};
    model.wheelRear = {0.0f, -0.65f, -0.15f};
    model.forksFront = {0.0f, 0.6f, 0.35f};
    model.forksRear = {0.0f, -0.2f, 0.0f};
    model.hasForksRear = true;
    model.wheelSizeFront = 0.67f;
    model.wheelSizeRear = 0.67f;
    model.bikeSteerAngle = 16.0f;
    model.modelId = 461;
    model.frontSeat = {0.0f, -0.1f, 0.45f};
    return model;
}

void Behaviour() {
    sa::HandlingDataMgr handling;
    Check(handling.LoadHandlingData(kHandling), "test handling loads");
    const int id = sa::HandlingDataMgr::GetHandlingId("BIKE");
    const sa::VehicleHandling& h = *handling.GetVehiclePointer(static_cast<unsigned>(id));
    const sa::BikeHandling& bh = *handling.GetBikeHandlingPointer(static_cast<unsigned>(id));
    Scene scene;
    scene.Box({-200.0f, -200.0f, -2.0f}, {200.0f, 200.0f, 0.0f});
    sa::VehiclePhysicsWorld physics(scene.world, scene.surfaces);
    auto bike = sa::MakeBike(TestBike(), h, bh, {0.0f, 0.0f, 0.9f}, 0.0f);
    Check(bike.kind == sa::VehicleKind::Bike, "a CBike");
    Check(bike.collision.lines.size() == 4, "four suspension lines");
    Check(bike.collision.lines[0].start.y > bike.collision.lines[1].start.y, "line 0 ahead of line 1");
    Check(bike.centreOfMass.z == 0.1f, "the constructor sets the centre of mass height to 0.1");
    sa::VehicleFrameInput input;
    for (int i = 0; i < 100; ++i) {
        input.timeInMilliseconds += 20;
        physics.ProcessFrame(bike, input);
    }
    Check(bike.numContactWheels > 0, "the bike stands on its wheels");
    Check(bike.matrix.up.z > 0.9f, "the rider keeps the bike upright");
    input.pad.accelerate = 255;
    for (int i = 0; i < 100; ++i) {
        input.timeInMilliseconds += 20;
        physics.ProcessFrame(bike, input);
    }
    Check(bike.moveSpeed.y > 0.2f, "full gas accelerates forward");
    Check(bike.wheelRotation[1] != 0.0f, "the rear wheel turns");
    input.pad.steerLeftRight = -128;
    for (int i = 0; i < 40; ++i) {
        input.timeInMilliseconds += 20;
        physics.ProcessFrame(bike, input);
    }
    Check(bike.steerAngle > 0.0f, "steering left gives a positive steer angle");
    Check(bike.turnSpeed.z > 0.0f, "the bike turns left");
    Check(bike.bike.leanAngle != 0.0f, "the bike leans into the turn");
    std::printf("bike: speed %.3f up %.3f lean %.3f\n", bike.moveSpeed.y, bike.matrix.up.z, bike.bike.leanAngle);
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

// The rider's clump as the oracle answers RpAnimBlendClumpGetAssociation: BIKE_FWD and BIKE_STILL.
class RiderAnims : public sa::PlayerMoveAnims {
public:
    sa::AnimAssociationState fwd, still, hop, pedal, sprint;
    RiderAnims() {
        hop.totalTime = 0.8f;
        pedal.totalTime = 0.6f;
        sprint.totalTime = 0.5f;
        fwd.totalTime = still.totalTime = 1.0f;
    }
    sa::AnimAssociationState* GetAssociation(std::int32_t animId) override {
        switch (animId) {
        case 199: return &fwd;
        case 195: return &still;
        case 206: return &hop;
        case 207: return &pedal;
        case 208: return &sprint;
        default: return nullptr;
        }
    }
    sa::AnimAssociationState* AddAnimation(std::int32_t, std::int32_t) override { return nullptr; }
    sa::AnimAssociationState* BlendAnimation(std::int32_t, std::int32_t animId, float) override {
        return GetAssociation(animId);
    }
    void SetCurrentTime(sa::AnimAssociationState& a, float time) override { a.currentTime = time; }
    void SetRestoreHeadingRateOnDelete(sa::AnimAssociationState&) override {}
    void DeleteAssociation(sa::AnimAssociationState&) override {}
};

// The player on a BMX as the oracle scripts CPlayerPed's sprint routines.
class Rider : public sa::BmxRider {
public:
    float sprintPress{}, sprintResults{}, energy{}, moveSpeed{};
    float ControlButtonSprint() override { return sprintPress; }
    float GetButtonSprintResults() override { return sprintResults; }
    void HandleSprintEnergy(bool, float) override {}
    float TimeCanRun() override { return energy; }
    void SetMoveSpeed(float value) override { moveSpeed = value; }
    float MoveSpeed() override { return moveSpeed; }
};

// The state line of tools/prepare_bike_oracle.py (BikeOracle.state).
std::string Serialise(const sa::VehiclePhysicsState& c, const sa::VehiclePhysicsWorld& w, const RiderAnims* anims = nullptr,
                      const Rider* rider = nullptr) {
    std::ostringstream out;
    const auto v3 = [&](const sa::Vector3& v) { out << Hex(v.x) << ' ' << Hex(v.y) << ' ' << Hex(v.z) << ' '; };
    const auto& b = c.bike;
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
    out << Hex(c.wheelRotation[0]) << ' ' << Hex(c.wheelRotation[1]) << ' ' << Hex(c.wheelSpeed[0]) << ' '
        << Hex(c.wheelSpeed[1]) << ' ' << Hex(c.wheelPosition[0]) << ' ' << Hex(c.wheelPosition[1]) << ' ';
    out << c.wheelStates[0] << ' ' << c.wheelStates[1] << ' ';
    out << Hex(c.steerAngle) << ' ' << Hex(c.secondSteerAngle) << ' ' << Hex(c.gasPedal) << ' ' << Hex(c.brakePedal)
        << ' ' << Hex(c.rawSteerAngle) << ' ';
    out << int{c.currentGear} << ' ' << Hex(c.gearChangeCount) << ' ';
    out << int{c.numContactWheels} << ' ' << int{c.numDriveWheelsOnGround} << ' '
        << int{c.numDriveWheelsOnGroundLastFrame} << ' ' << int{c.fakePhysics} << ' ';
    out << int{c.numEntitiesCollided};
    for (const auto e : c.collidedEntities) out << ' ' << e;
    out << ' ' << c.lastCollisionTime << ' ' << Hex(c.damageIntensity) << ' ' << c.damageEntity << ' '
        << c.pieceType << ' ';
    v3(c.lastCollisionImpactVelocity);
    v3(c.lastCollisionPosn);
    out << Hex(c.movingSpeed) << ' ';
    out << int{c.contactSurface} << ' ' << c.entityWeAreOn << ' ';
    out << c.wheelSkidmarkType[0] << ' ' << c.wheelSkidmarkType[1] << ' ' << int{c.wheelSkidmarkMuddy[0]} << ' '
        << int{c.wheelSkidmarkMuddy[1]} << ' ';
    for (const auto l : c.collisionLighting) out << int{l} << ' ';
    out << Hex(b.barSteerAngle) << ' ' << Hex(b.leanAngle) << ' ' << Hex(b.desiredLeanAngle) << ' '
        << Hex(b.leanForward) << ' ' << Hex(b.animLeanLeft) << ' ' << Hex(b.animLeanForward) << ' ' << int{b.flags}
        << ' ';
    v3(b.averageGroundNormal);
    v3(b.groundRight);
    out << Hex(c.tireTemperature) << ' ' << b.brakesOn << ' ' << int{b.testPedCollision} << ' ';
    out << Hex(w.bikeWheelThrust) << ' ' << w.bikeWheelStates[0] << ' ' << w.bikeWheelStates[1] << ' '
        << int{w.bikeWheelAlreadySkidding};
    if (c.kind == sa::VehicleKind::Bmx && anims && rider) {
        out << ' ' << Hex(b.controlJump) << ' ' << Hex(b.controlPedaling) << ' ' << Hex(b.sprintLeanAngle) << ' '
            << int{b.freewheeling} << ' ' << anims->hop.flags << ' ' << Hex(anims->hop.blendDelta) << ' '
            << Hex(anims->hop.currentTime) << ' ' << Hex(anims->hop.speed) << ' ' << Hex(rider->moveSpeed);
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

sa::ColModel ReadCollision(std::istream& in) {
    sa::ColModel col;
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
    return col;
}

std::string ModelLine(const sa::VehiclePhysicsState& bike) {
    std::ostringstream out;
    const auto& col = bike.collision;
    const auto& b = bike.bike;
    const auto v3 = [&](const sa::Vector3& v) { out << Hex(v.x) << ' ' << Hex(v.y) << ' ' << Hex(v.z) << ' '; };
    v3(col.boxMin);
    v3(col.boxMax);
    v3(col.sphereCentre);
    out << Hex(col.sphereRadius) << ' ';
    for (const auto& l : col.lines) {
        v3(l.start);
        v3(l.end);
    }
    out << Hex(bike.wheelPosition[0]) << ' ' << Hex(bike.wheelPosition[1]) << ' ' << Hex(b.wheelOriginalHeights[0])
        << ' ' << Hex(b.wheelOriginalHeights[1]) << ' ';
    for (const float f : bike.suspensionSpringLength) out << Hex(f) << ' ';
    for (const float f : bike.suspensionLineLength) out << Hex(f) << ' ';
    out << Hex(b.heightAboveRoad) << ' ' << Hex(b.swingArmLength) << ' ' << Hex(b.forkYOffset) << ' '
        << Hex(b.forkZOffset) << ' ' << Hex(b.steerAngleTan) << ' ';
    for (const auto& s : col.spheres) {
        v3(s.centre);
        out << Hex(s.radius) << ' ';
    }
    std::string text = out.str();
    text.pop_back();
    return text;
}

// ProcessFrame stage by stage, printing the state after each (SA_BIKE_TRACE=scene:frame, the
// same as the oracle's --trace).
void TracedFrame(sa::VehiclePhysicsWorld& physics, sa::VehiclePhysicsState& bike, const sa::VehicleFrameInput& input) {
    const auto safe = [&] { return (bike.entityFlags & sa::VehicleEntityFlag::kIsInSafePosition) != 0; };
    const auto print = [&](const char* label) {
        std::cerr << label << ": " << Serialise(bike, physics) << '\n';
        for (int i = 0; i < 8; ++i) {
            const auto& p = physics.colPoints[static_cast<std::size_t>(i)];
            std::cerr << "   cp " << Hex(p.point.x) << ' ' << Hex(p.point.y) << ' ' << Hex(p.point.z) << ' '
                      << Hex(p.normal.x) << ' ' << Hex(p.normal.y) << ' ' << Hex(p.normal.z) << ' ' << Hex(p.depth)
                      << ' ' << int{p.surfaceA} << ' ' << int{p.pieceA} << ' ' << int{p.lightingA} << ' '
                      << int{p.surfaceB} << ' ' << int{p.pieceB} << ' ' << int{p.lightingB} << '\n';
        }
    };
    physics.ProcessControl(bike, input);
    print("control");
    physics.noMoreCollisionTorque = false;
    if (!safe()) {
        physics.ProcessCollision(bike);
        print("collision");
    }
    physics.noMoreCollisionTorque = true;
    for (int i = 0; i < 4; ++i) {
        if (!safe()) {
            physics.ProcessCollision(bike);
            print("collision");
        }
    }
    if (!safe()) {
        bike.entityFlags |= sa::VehicleEntityFlag::kIsStuck;
        physics.ProcessCollision(bike);
        print("stuck collision");
        if (!safe()) {
            bike.entityFlags |= sa::VehicleEntityFlag::kIsStuck;
        }
    }
    physics.secondShift = false;
    if (!safe()) {
        physics.ProcessShift(bike);
        print("shift");
        if (!safe()) {
            bike.entityFlags |= sa::VehicleEntityFlag::kIsStuck;
        }
    }
    physics.secondShift = true;
    if (!safe()) {
        physics.ProcessShift(bike);
        print("second shift");
        if (!safe()) {
            bike.entityFlags |= sa::VehicleEntityFlag::kIsStuck;
            std::cerr << "(stuck damping not traced)\n";
        }
    }
    physics.PreRender(bike);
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
    static_assert(sizeof(sa::BikeHandling) == 64 && std::is_trivially_copyable_v<sa::BikeHandling>);
    std::ifstream fixture(fixturePath);
    if (!fixture) {
        std::cerr << "fixture missing\n";
        return 1;
    }
    std::map<std::string, std::vector<sa::ColFileEntry>> files;
    std::unique_ptr<sa::CollisionWorld> world;
    std::unique_ptr<sa::VehiclePhysicsWorld> physics;
    sa::VehiclePhysicsState bike;
    sa::BikeModelSetup model;
    sa::VehicleHandling handling{};
    sa::BikeHandling bikeHandling{};
    RiderAnims rider;
    Rider bmxRider;
    float skill = 1.0f;
    bool sceneFailed = false;
    int scenes = 0, frames = 0, failedScenes = 0, sceneFrame = 0, touching = 0, walls = 0, airborne = 0;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "scene") {
            int index = 0, handlingIndex = 0;
            std::string name, mode;
            in >> index >> name >> handlingIndex >> mode;
            skill = F(in);
            world = std::make_unique<sa::CollisionWorld>();
            physics = std::make_unique<sa::VehiclePhysicsWorld>(*world, surfaces);
            sceneFailed = false;
            sceneFrame = 0;
            ++scenes;
        } else if (kind == "vehicle") {
            model = {};
            int bmx = 0;
            in >> model.modelId >> bmx;
            model.bmx = bmx != 0;
            model.wheelSizeFront = F(in);
            model.wheelSizeRear = F(in);
            model.bikeSteerAngle = F(in);
            model.wheelFront = V(in);
            model.wheelRear = V(in);
            model.forksFront = V(in);
            model.frontSeat = V(in);
            int forks = 0;
            in >> forks;
            model.hasForksRear = forks != 0;
            model.forksRear = V(in);
            model.collision = ReadCollision(in);
        } else if (kind == "handling") {
            std::array<std::uint32_t, 56 + 16> words{};
            for (auto& w : words) {
                std::string token;
                in >> token;
                w = static_cast<std::uint32_t>(std::stoul(token, nullptr, 16));
            }
            std::memcpy(&handling, words.data(), sizeof handling);
            std::memcpy(&bikeHandling, words.data() + 56, sizeof bikeHandling);
            const auto id = static_cast<unsigned>(handling.vehicleId);
            const auto* loaded = handlingData.GetVehiclePointer(id);
            const auto* loadedBike = handlingData.GetBikeHandlingPointer(id);
            const auto* a = reinterpret_cast<const char*>(loaded);
            const auto* b = reinterpret_cast<const char*>(&handling);
            if (!loaded || std::memcmp(a, b, 0x90) != 0 || std::memcmp(a + 0x94, b + 0x94, 224 - 0x94) != 0 ||
                !loadedBike ||
                std::memcmp(reinterpret_cast<const char*>(loadedBike) + 4,
                            reinterpret_cast<const char*>(&bikeHandling) + 4, 60) != 0) {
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
            sa::Matrix m;
            m.right = V(in);
            m.forward = V(in);
            m.up = V(in);
            m.position = V(in);
            world->AddBuilding({world->AddModel(*found), m, uses != 0});
        } else if (kind == "bike") {
            const sa::Vector3 position = V(in);
            const float heading = F(in);
            bike = sa::MakeBike(model, handling, bikeHandling, position, heading);
            bike.moveSpeed = V(in);
            rider = RiderAnims{};
            bmxRider = Rider{};
        } else if (kind == "setup") {
            // The oracle's matrix comes from Python's cos and sin: take its rotation as given.
            bike.matrix.right = V(in);
            bike.matrix.forward = V(in);
            bike.matrix.up = V(in);
            const std::string expected = line.substr(6);
            const auto actual = Serialise(bike, *physics, &rider, &bmxRider);
            if (actual != expected) {
                std::cerr << "scene " << scenes - 1 << " set-up: " << FirstDifference(actual, expected) << '\n';
                sceneFailed = true;
                ++failedScenes;
            }
        } else if (kind == "lines") {
            const std::string expected = line.substr(6);
            const auto actual = ModelLine(bike);
            if (actual != expected) {
                std::cerr << "scene " << scenes - 1 << " suspension lines: " << FirstDifference(actual, expected)
                          << '\n';
                sceneFailed = true;
                ++failedScenes;
            }
        } else if (kind == "abandon") {
            // The rider is gone: STATUS_ABANDONED or STATUS_WRECKED without CVehicle::m_pDriver.
            int status = 0, stand = 0;
            in >> status >> stand;
            bike.status = static_cast<std::uint8_t>(status);
            bike.bike.hasRider = false;
            if (stand != 0) {
                bike.bike.flags = static_cast<std::uint8_t>(bike.bike.flags | 0x10);
            }
        } else if (kind == "step") {
            if (sceneFailed) {
                continue;
            }
            sa::VehicleFrameInput input;
            input.timeStep = F(in);
            int lr = 0, ud = 0, accelerate = 0, brake = 0, handbrake = 0;
            in >> input.timeInMilliseconds >> lr >> ud >> accelerate >> brake >> handbrake;
            input.pad.steerLeftRight = static_cast<std::int16_t>(lr);
            input.pad.steerUpDown = static_cast<std::int16_t>(ud);
            input.pad.accelerate = static_cast<std::int16_t>(accelerate);
            input.pad.brake = static_cast<std::int16_t>(brake);
            input.pad.handbrake = handbrake != 0;
            rider.fwd.blendAmount = F(in);
            rider.fwd.currentTime = F(in);
            rider.still.blendAmount = F(in);
            input.rider = &rider;
            if (bike.kind == sa::VehicleKind::Bmx) {
                bmxRider.sprintPress = F(in);
                bmxRider.sprintResults = F(in);
                bmxRider.energy = F(in);
                rider.hop.blendAmount = F(in);
                rider.pedal.blendAmount = F(in);
                rider.pedal.currentTime = F(in);
                rider.sprint.blendAmount = F(in);
                rider.sprint.currentTime = F(in);
                int sprint = 0, ls1 = 0, ls1Before = 0, launched = 0;
                in >> sprint >> ls1 >> ls1Before >> launched;
                input.pad.sprint = sprint != 0;
                input.pad.leftShoulder1 = ls1 != 0;
                input.pad.leftShoulder1Before = ls1Before != 0;
                input.bmxRider = &bmxRider;
                // The playing bunny hop advances 0.05 s a frame; its end calls LaunchBunnyHopCB.
                int launch = 0;
                if ((rider.hop.flags & 1) != 0) {
                    rider.hop.currentTime = rider.hop.currentTime + 0.05f;
                    if (!(rider.hop.currentTime < rider.hop.totalTime)) {
                        rider.hop.flags = static_cast<std::uint16_t>(rider.hop.flags & ~1);
                        input.statModifiers.fill(skill);
                        physics->LaunchBunnyHop(bike, input);
                        launch = 1;
                    }
                }
                if (launch != launched) {
                    std::cerr << "scene " << scenes - 1 << " frame " << sceneFrame << ": bunny hop launch differs\n";
                }
            }
            input.frameCounter = static_cast<std::uint32_t>(sceneFrame);
            input.statModifiers.fill(skill);
            input.drivingSkill = skill;
            std::string equals;
            in >> equals;
            std::string expected;
            std::getline(in, expected);
            expected.erase(0, expected.find_first_not_of(' '));
            const char* trace = std::getenv("SA_BIKE_TRACE");
            if (trace && std::to_string(scenes - 1) + ":" + std::to_string(sceneFrame) == trace) {
                TracedFrame(*physics, bike, input);
            } else {
                physics->ProcessFrame(bike, input);
            }
            ++sceneFrame;
            ++frames;
            touching += bike.numContactWheels > 0;
            airborne += bike.numContactWheels == 0;
            walls += bike.HasHitWall();
            const auto actual = Serialise(bike, *physics, &rider, &bmxRider);
            if (actual != expected) {
                sceneFailed = true;
                ++failedScenes;
                if (failedScenes <= 10) {
                    std::cerr << "scene " << scenes - 1 << " frame " << sceneFrame - 1 << ": "
                              << FirstDifference(actual, expected) << '\n';
                    if (std::getenv("SA_BIKE_VERBOSE")) {
                        std::cerr << "  port " << actual << "\n  exe  " << expected << '\n';
                    }
                }
            }
        }
    }
    std::cout << scenes << " scenes, " << frames << " frames compared (" << touching << " on wheels, " << airborne
              << " in the air, " << walls << " against walls), " << failedScenes << " scenes differ\n";
    return failedScenes == 0 && scenes > 0 ? 0 : 1;
}

}

// CBike::ProcessEntityCollision (0x6BDEA0) against another vehicle (bug 258): a bike ridden into
// a bike that stands is stopped by it and pushes it; both record the other. Without the vehicle
// lists (vehicleAt) the same run goes straight through, as every bike did before.
void BikeAgainstBike() {
    sa::HandlingDataMgr handling;
    Check(handling.LoadHandlingData(kHandling), "test handling loads");
    const int id = sa::HandlingDataMgr::GetHandlingId("BIKE");
    const sa::VehicleHandling& h = *handling.GetVehiclePointer(static_cast<unsigned>(id));
    const sa::BikeHandling& bh = *handling.GetBikeHandlingPointer(static_cast<unsigned>(id));
    const auto run = [&](bool collide, float& closest, bool& recorded, float& pushed) {
        Scene scene;
        scene.Box({-200.0f, -200.0f, -2.0f}, {200.0f, 200.0f, 0.0f});
        sa::PedPhysicsWorld physicals(scene.world, scene.surfaces);
        sa::VehiclePhysicsWorld physics(scene.world, scene.surfaces);
        physics.objects = &physicals;
        std::vector<sa::VehiclePhysicsState> bikes;
        bikes.push_back(sa::MakeBike(TestBike(), h, bh, {0.0f, 0.0f, 0.9f}, 0.0f));
        bikes.push_back(sa::MakeBike(TestBike(), h, bh, {0.0f, 6.0f, 0.9f}, 0.0f));
        const auto model = scene.world.AddModel(bikes[0].collision);
        for (auto& bike : bikes) {
            bike.worldEntity = scene.world.AddVehicle({model, bike.matrix, true});
        }
        physics.vehicleAt = [&](std::int32_t entity) -> sa::VehiclePhysicsState* {
            if (!collide) {
                return nullptr;
            }
            for (auto& bike : bikes) {
                if (bike.worldEntity == entity) {
                    return &bike;
                }
            }
            return nullptr;
        };
        sa::VehiclePhysicsState* const order[]{&bikes[1], &bikes[0]};
        sa::VehicleFrameInput input;
        closest = 100.0f;
        recorded = false;
        for (int i = 0; i < 200; ++i) {
            input.timeInMilliseconds += 20;
            // Kept upright and driven straight: only the collision between the two is looked at.
            for (auto& bike : bikes) {
                bike.matrix.right = {1.0f, 0.0f, 0.0f};
                bike.matrix.forward = {0.0f, 1.0f, 0.0f};
                bike.matrix.up = {0.0f, 0.0f, 1.0f};
                bike.turnSpeed = {};
            }
            if (i < 60) {
                bikes[0].moveSpeed.y = 0.2f;
            }
            for (auto& bike : bikes) {
                physics.ProcessControl(bike, input);
            }
            physics.ProcessCollisionPasses(order);
            for (auto& bike : bikes) {
                scene.world.MutableMatrix(bike.worldEntity) = bike.matrix;
                scene.world.RemoveAndAddVehicle(bike.worldEntity);
                for (std::uint8_t k = 0; k < bike.numEntitiesCollided; ++k) {
                    recorded = recorded ||
                        scene.world.KindAt(bike.collidedEntities[k]) == sa::CollisionWorld::EntityKind::Vehicle;
                }
            }
            const float gap = bikes[1].matrix.position.y - bikes[0].matrix.position.y;
            closest = gap < closest ? gap : closest;
        }
        pushed = bikes[1].matrix.position.y;
    };
    float closest = 0.0f, pushed = 0.0f;
    bool recorded = false;
    run(true, closest, recorded, pushed);
    Check(recorded, "the bikes recorded each other");
    Check(closest > 1.0f, "the bike behind stays out of the one ahead (closest " + std::to_string(closest) + ")");
    Check(pushed > 6.05f, "the bike ahead was pushed (y " + std::to_string(pushed) + ")");
    run(false, closest, recorded, pushed);
    Check(closest < 0.5f, "without vehicleAt the bikes pass through each other (closest " + std::to_string(closest) + ")");
}

int main(int argc, char** argv) {
    if (argc == 3) {
        return Compare(argv[1], argv[2]);
    }
    Behaviour();
    BikeAgainstBike();
    if (failures != 0) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "bike physics: ok\n";
    return 0;
}
