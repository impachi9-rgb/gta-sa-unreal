#include "CameraCollision.h"
#include "CameraNearClip.h"
#include "CollisionWorld.h"
#include "FollowCamera.h"

#include <bit>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

// Compares sa::ImproveNearClip, FollowCamera::CameraColDetAndReact with a vehicle to ignore,
// CameraCollision::VehicleModeSpecialCases and FollowCamera::LookBehindVehicle / LookRightVehicle
// with CCamera::ImproveNearClip (0x516B20), CameraColDetAndReact (0x520190),
// CameraVehicleModeSpecialCases (0x50CDE0), CCam::LookBehind (0x520690) and CCam::LookRight
// (0x520E40) of gta_sa.exe 1.0 US run in Unicorn (tools/prepare_camera_near_clip_oracle.py).
// Argument: the fixture.
namespace {

float Float(const std::string& hex) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
}

std::uint32_t Bits(float value) { return std::bit_cast<std::uint32_t>(value); }

std::vector<std::string> Split(const std::string& text, char separator) {
    std::vector<std::string> parts;
    std::string part;
    std::istringstream in(text);
    while (std::getline(in, part, separator)) {
        parts.push_back(part);
    }
    return parts;
}

std::vector<float> Floats(const std::string& text) {
    std::vector<float> values;
    for (const std::string& part : Split(text, ',')) {
        values.push_back(Float(part));
    }
    return values;
}

sa::Vector3 Vec(const std::string& text) {
    const auto v = Floats(text);
    return {v.at(0), v.at(1), v.at(2)};
}

class Environment final : public sa::NearClipEnvironment {
public:
    float ground{};
    bool hasWater{};
    float water{};
    sa::ColModel model;
    bool hasModel{};
    float GroundHeight() override { return ground; }
    bool WaterLevel(const sa::Vector3&, float& level) override {
        if (hasWater) {
            level = water;
        }
        return hasWater;
    }
    bool PedHitModel(sa::ColModel& out) override {
        out = model;
        return hasModel;
    }
};

class ConeStub final : public sa::CameraCollisionWorld {
public:
    bool hit{};
    float distance{};
    bool called{};
    float radius{}, minDistance{};
    int specialCases{}, clears{};
    void VehicleModeSpecialCases(const sa::Vector3&, std::int32_t) override { ++specialCases; }
    void ClearExtraEntities() override { ++clears; }
    bool CameraConeCastVsWorldCollision(const sa::ColSphere& lookAt, const sa::ColSphere&, float& out,
                                        float minimum) override {
        called = true;
        radius = lookAt.radius;
        minDistance = minimum;
        if (hit) {
            out = distance;
        }
        return hit;
    }
};

int failures = 0;
int compared = 0;

void Check(bool ok, const std::string& what, const std::string& line) {
    if (!ok) {
        if (++failures <= 20) {
            std::cerr << "mismatch: " << what << "\n  " << line << "\n";
        }
    }
}

void Improve(const std::vector<std::string>& t, const std::string& line) {
    const std::string& kind = t.at(1);
    sa::ImproveNearClipInputs in;
    in.nearClip = Float(t.at(2));
    in.source = Vec(t.at(3));
    in.target = Vec(t.at(4));
    in.front = Vec(t.at(5));
    in.fov = Float(t.at(6));
    in.curDistForCam = Float(t.at(7));
    in.lastCollisionRadius = Float(t.at(8));
    in.pedZoom = static_cast<std::uint32_t>(std::stoul(t.at(9)));
    Environment env;
    env.ground = Float(t.at(10));
    sa::FollowCameraPed ped;
    if (kind == "vehicle") {
        in.hasVehicle = true;
        in.vehicleSubType = std::stoi(t.at(11));
    } else if (kind == "ped") {
        ped.isStanding = t.at(12) == "1";
        ped.swimming = t.at(13) == "1";
        ped.swimState = static_cast<std::int16_t>(std::stoi(t.at(14)));
        ped.usingParachute = t.at(15) == "1";
        ped.jetPack = t.at(16) == "1";
        if (t.at(17) != "-") {
            env.hasWater = true;
            env.water = Float(t.at(17));
        }
        if (t.at(18) != "-") {
            env.hasModel = true;
            for (const std::string& s : Split(t.at(18), ';')) {
                const auto parts = Split(s, ',');
                sa::ColSphere sphere;
                sphere.centre = {Float(parts.at(0)), Float(parts.at(1)), Float(parts.at(2))};
                sphere.radius = Float(parts.at(3));
                sphere.surface.flag = static_cast<std::uint8_t>(std::stoi(parts.at(4)));
                env.model.spheres.push_back(sphere);
            }
        }
        in.ped = &ped;
    }
    const sa::ImproveNearClipResult r = sa::ImproveNearClip(in, env);
    ++compared;
    Check(r.set == (t.at(19) != "0"), "improve: set", line);
    Check(Bits(r.nearClip) == Bits(Float(t.at(20))), "improve: plane", line);
}

void ColDet(const std::vector<std::string>& t, const std::string& line) {
    sa::FollowCamera camera;
    auto& s = camera.State();
    s.colVarsIndex = static_cast<std::uint8_t>(std::stoi(t.at(1)));
    s.curDistForCam = Float(t.at(2));
    const float timeStep = Float(t.at(3));
    s.colLastSourceSet = t.at(4) == "1";
    s.colLastSource = Vec(t.at(5));
    s.colVehicleModel = std::stoi(t.at(6));
    s.colVehicleLowestZ = Float(t.at(7));
    sa::Vector3 source = Vec(t.at(8));
    const sa::Vector3 target = Vec(t.at(9));
    ConeStub cone;
    cone.hit = t.at(10) == "1";
    cone.distance = Float(t.at(11));
    std::size_t i = 12;
    const bool hasVehicle = t.at(i++) == "1";
    sa::FollowCarVehicle vehicle;
    if (hasVehicle) {
        vehicle.modelId = static_cast<std::int16_t>(std::stoi(t.at(i++)));
        vehicle.vehicleType = std::stoi(t.at(i++));
        vehicle.vehicleSubType = std::stoi(t.at(i++));
        const auto m = Floats(t.at(i++));
        vehicle.matrix.right = {m[0], m[1], m[2]};
        vehicle.matrix.forward = {m[3], m[4], m[5]};
        vehicle.matrix.up = {m[6], m[7], m[8]};
        vehicle.matrix.position = {m[9], m[10], m[11]};
        const auto box = Floats(t.at(i++));
        vehicle.boxMin = {box[0], box[1], box[2]};
        vehicle.boxMax = {box[3], box[4], box[5]};
        // 0x520260: the lowest sphere bottom from 100 down.
        vehicle.lowestSphereZ = 100.f;
        if (t.at(i) != "-") {
            for (const std::string& sphere : Split(t.at(i), ';')) {
                const auto v = Floats(sphere);
                const float bottom = v.at(2) - v.at(3);
                if (bottom < vehicle.lowestSphereZ) {
                    vehicle.lowestSphereZ = bottom;
                }
            }
        }
        ++i;
    } else {
        ++i; // "-"
    }
    if (t.at(i++) != "=>") {
        Check(false, "coldet: format", line);
        return;
    }
    // The original reads an unset local when source and target coincide (follow-camera.ru.md).
    if (source.x == target.x && source.y == target.y && source.z == target.z) {
        return;
    }
    sa::FollowCameraOutputs out;
    camera.CameraColDetAndReact(source, target, timeStep, &cone, out, hasVehicle ? &vehicle : nullptr);
    ++compared;
    const sa::Vector3 expected = Vec(t.at(i++));
    Check(Bits(source.x) == Bits(expected.x) && Bits(source.y) == Bits(expected.y) && Bits(source.z) == Bits(expected.z),
          "coldet: source", line);
    Check(Bits(s.curDistForCam) == Bits(Float(t.at(i++))), "coldet: curDistForCam", line);
    const std::string planes = t.at(i++);
    if (planes == "-") {
        Check(!out.nearClipSet, "coldet: no near clip", line);
    } else {
        const auto values = Floats(planes);
        Check(out.nearClipSet && Bits(out.nearClip) == Bits(values.back()), "coldet: near clip", line);
    }
    Check(Bits(s.lastCollisionRadius) == Bits(Float(t.at(i++))), "coldet: radius", line);
    const std::string coneText = t.at(i++);
    if (coneText == "-") {
        Check(!cone.called, "coldet: no cast", line);
    } else {
        const auto c = Floats(coneText);
        Check(cone.called && Bits(cone.radius) == Bits(c.at(0)) && Bits(cone.minDistance) == Bits(c.at(1)),
              "coldet: cast arguments", line);
    }
    Check(s.colVehicleModel == std::stoi(t.at(i++)), "coldet: cached model", line);
    Check(Bits(s.colVehicleLowestZ) == Bits(Float(t.at(i++))), "coldet: cached lowest", line);
}

bool Same(const sa::Vector3& a, const sa::Vector3& b) {
    return Bits(a.x) == Bits(b.x) && Bits(a.y) == Bits(b.y) && Bits(a.z) == Bits(b.z);
}

// A look behind or to a side from the car camera of a car or a train (bug 12).
void Look(const std::vector<std::string>& t, const std::string& line) {
    sa::FollowCamera camera;
    auto& s = camera.State();
    std::size_t i = 1;
    const std::int32_t mode = std::stoi(t.at(i++));
    const std::string look = t.at(i++);
    s.colVarsIndex = static_cast<std::uint8_t>(std::stoi(t.at(i++)));
    s.curDistForCam = Float(t.at(i++));
    const float timeStep = Float(t.at(i++));
    s.colLastSourceSet = t.at(i++) == "1";
    s.colLastSource = Vec(t.at(i++));
    s.colVehicleModel = std::stoi(t.at(i++));
    s.colVehicleLowestZ = Float(t.at(i++));
    s.caMaxDistance = Float(t.at(i++));
    s.targetCoorsForFudgeInter = Vec(t.at(i++));
    s.front = Vec(t.at(i++));
    s.up = Vec(t.at(i++));
    s.source = Vec(t.at(i++));
    s.carLookAt = Vec(t.at(i++));
    ConeStub cone;
    cone.hit = t.at(i++) == "1";
    cone.distance = Float(t.at(i++));
    sa::FollowCarVehicle vehicle;
    vehicle.modelId = static_cast<std::int16_t>(std::stoi(t.at(i++)));
    vehicle.vehicleType = std::stoi(t.at(i++));
    vehicle.vehicleSubType = std::stoi(t.at(i++));
    const auto m = Floats(t.at(i++));
    vehicle.matrix.right = {m[0], m[1], m[2]};
    vehicle.matrix.forward = {m[3], m[4], m[5]};
    vehicle.matrix.up = {m[6], m[7], m[8]};
    vehicle.matrix.position = {m[9], m[10], m[11]};
    const auto box = Floats(t.at(i++));
    vehicle.boxMin = {box[0], box[1], box[2]};
    vehicle.boxMax = {box[3], box[4], box[5]};
    vehicle.moveSpeed = Vec(t.at(i++));
    vehicle.lowestSphereZ = 100.f;
    for (const std::string& sphere : Split(t.at(i++), ';')) {
        const auto v = Floats(sphere);
        const float bottom = v.at(2) - v.at(3);
        if (bottom < vehicle.lowestSphereZ) {
            vehicle.lowestSphereZ = bottom;
        }
    }
    vehicle.towedEntity = -1;
    if (t.at(i++) != "=>") {
        Check(false, "look: format", line);
        return;
    }
    sa::FollowCameraOutputs out;
    if (look == "behind") {
        camera.LookBehindVehicle(vehicle, false, timeStep, &cone, out, mode);
    } else {
        camera.LookRightVehicle(vehicle, false, look == "right", timeStep, &cone, out, mode);
    }
    ++compared;
    Check(Same(s.source, Vec(t.at(i++))),
          "look: source (port " + std::to_string(s.source.x) + "," + std::to_string(s.source.y) + "," +
              std::to_string(s.source.z) + ")",
          line);
    Check(Same(s.front, Vec(t.at(i++))), "look: front", line);
    Check(Same(s.up, Vec(t.at(i++))), "look: up", line);
    const std::string flags = std::string(1, s.lookingBehind ? '1' : '0') + (s.lookingLeft ? '1' : '0') +
        (s.lookingRight ? '1' : '0');
    Check(flags == t.at(i++), "look: looking flags", line);
    Check(Bits(s.curDistForCam) == Bits(Float(t.at(i++))), "look: curDistForCam", line);
    const std::string planes = t.at(i++);
    if (planes == "-") {
        Check(!out.nearClipSet, "look: no near clip", line);
    } else {
        Check(out.nearClipSet && Bits(out.nearClip) == Bits(Floats(planes).back()), "look: near clip", line);
    }
    const std::string coneText = t.at(i++);
    if (coneText == "-") {
        Check(!cone.called, "look: no cast", line);
    } else {
        const auto c = Floats(coneText);
        Check(cone.called && Bits(cone.radius) == Bits(c.at(0)) && Bits(cone.minDistance) == Bits(c.at(1)),
              "look: cast arguments", line);
    }
    Check(out.improveNearClip == (t.at(i++) != "0"), "look: ImproveNearClip", line);
    Check(cone.clears == 1 && cone.specialCases == 1, "look: CameraVehicleModeSpecialCases", line);
}

void Special(const std::vector<std::string>& t, const std::string& line) {
    sa::CollisionWorld world;
    sa::CameraCollision cast(world);
    const std::string& flags = t.at(4);
    cast.collideWithVehicles = flags[0] == '1';
    cast.collideWithObjects = flags[1] == '1';
    cast.collideWithBuildings = flags[2] == '1';
    cast.collideWithPeds = flags[3] == '1';
    cast.vehicleRelativeSpeed = Float(t.at(5));
    cast.extraEntitiesToIgnore.assign(static_cast<std::size_t>(std::stoi(t.at(3))), 1);
    const bool towed = t.at(2) == "1";
    cast.VehicleModeSpecialCases(Vec(t.at(1)), towed ? 5 : -1);
    ++compared;
    const std::string after = std::string(1, cast.collideWithVehicles ? '1' : '0') + (cast.collideWithObjects ? '1' : '0') +
        (cast.collideWithBuildings ? '1' : '0') + (cast.collideWithPeds ? '1' : '0');
    Check(after == t.at(7), "special: flags", line);
    Check(Bits(cast.vehicleRelativeSpeed) == Bits(Float(t.at(8))), "special: relative speed", line);
    Check(cast.extraEntitiesToIgnore.size() == std::stoul(t.at(9)), "special: extra count", line);
    const bool towedLast = !cast.extraEntitiesToIgnore.empty() && cast.extraEntitiesToIgnore.back() == 5;
    Check(towedLast == (t.at(10) == "1"), "special: towed entity", line);
}

}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: camera_near_clip_comparison <fixture>\n";
        return 2;
    }
    std::ifstream fixture(argv[1]);
    if (!fixture) {
        std::cerr << "cannot open " << argv[1] << "\n";
        return 2;
    }
    std::string line;
    while (std::getline(fixture, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const auto tokens = Split(line, ' ');
        if (tokens[0] == "improve") {
            Improve(tokens, line);
        } else if (tokens[0] == "coldet") {
            ColDet(tokens, line);
        } else if (tokens[0] == "look") {
            Look(tokens, line);
        } else if (tokens[0] == "special") {
            Special(tokens, line);
        } else {
            Check(false, "unknown line", line);
        }
    }
    std::cout << compared << " cases, " << failures << " mismatches\n";
    return failures == 0 && compared > 0 ? 0 : 1;
}
