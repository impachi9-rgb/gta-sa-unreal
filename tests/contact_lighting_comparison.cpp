#include "EntityLighting.h"
#include "PedPhysics.h"
#include "VehiclePhysics.h"

#include <array>

#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

// The contact surface brightness (CPhysical::m_fContactSurfaceBrightness): behaviour checks,
// and with a fixture from tools/prepare_contact_lighting_oracle.py the bitwise comparison with
// tColLighting::GetCurrentLighting (0x59F0C0), CVehicle::CalculateLightingFromCollision
// (0x6D0CF0) and the ped's update in CPed::ProcessEntityCollision (0x5E2530) run in Unicorn.
// Arguments for the comparison: fixture file, converted content folder.
namespace {

int failures{};

void Check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}

bool Near(float a, float b) {
    return std::fabs(a - b) < 1e-6f;
}

void Behaviour() {
    // Day in the low nibble, night in the high one; each 0..15 maps to 0..0.5.
    Check(Near(sa::ColLightingCurrent(0x0F, 0.0f), 0.5f), "day 15 at noon is 0.5");
    Check(Near(sa::ColLightingCurrent(0x0F, 1.0f), 0.0f), "night 0 at night is 0");
    Check(Near(sa::ColLightingCurrent(0xF0, 0.5f), 0.25f), "half way between day 0 and night 15");
    Check(Near(sa::ColLightingCurrent(0x0F, 0.0f, 1.0f), 1.0f), "the scale multiplies");
    // The ped: other peds take the ground's lighting at once, players ease towards it.
    Check(Near(sa::PedContactSurfaceBrightness(1.0f, 0x06, 0.0f, 1.0f, false), 0.2f), "a ped takes it at once");
    Check(Near(sa::PedContactSurfaceBrightness(1.0f, 0x06, 0.0f, 1.0f, true), 0.2f * 0.1f + 0.9f),
          "a player moves a tenth of the way per unit time step");
    Check(Near(sa::PedContactSurfaceBrightness(0.0f, 0x06, 0.0f, 10.0f, true), 0.2f),
          "a time step of 10 takes the whole way");
    // The vehicle: the mean of its four wheels.
    Check(Near(sa::VehicleContactSurfaceBrightness({0x0F, 0x0F, 0x00, 0x00}, 0.0f), 0.25f), "the mean of the wheels");
    Check(Near(sa::VehicleContactSurfaceBrightness({0x48, 0x48, 0x48, 0x48}, 1.0f), 4.0f / 30.0f),
          "the constructor's 0x48 at night");
    // A darker ground darkens the entity's light multiplier.
    const sa::TimeCycle cycle;
    Check(sa::EntityLightingMultiplier(cycle, sa::ColLightingCurrent(0x02, 0.0f), 1.0f) <
              sa::EntityLightingMultiplier(cycle, sa::ColLightingCurrent(0x0E, 0.0f), 1.0f),
          "a darker surface lights the entity less");
    sa::VehiclePhysicsState car;
    Check(car.collisionLighting[3] == 0x48 && car.contactSurfaceBrightness == 1.0f, "vehicle start values");
    sa::PedPhysicsState ped;
    Check(ped.contactSurfaceBrightness == 1.0f, "ped start value");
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

std::string Hex(float value) {
    std::ostringstream out;
    out << std::hex << std::bit_cast<std::uint32_t>(value);
    std::string text = out.str();
    return std::string(8 - text.size(), '0') + text;
}

// The ped state line of prepare_ped_physics_oracle.PedOracle.state.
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
    int pedType = 0;
    float balance = 1.0f, startBrightness = 1.0f;
    int colRecords = 0, colFailures = 0, vehRecords = 0, vehFailures = 0;
    int scenes = 0, frames = 0, failedScenes = 0, changed = 0;
    bool sceneFailed = false;
    std::string line;
    while (std::getline(fixture, line)) {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "col") {
            int lighting = 0;
            in >> lighting;
            const float b = F(in), scale = F(in), expected = F(in);
            const float actual = sa::ColLightingCurrent(static_cast<std::uint8_t>(lighting), b, scale);
            ++colRecords;
            if (std::bit_cast<std::uint32_t>(actual) != std::bit_cast<std::uint32_t>(expected) && ++colFailures <= 5) {
                std::cerr << line << ": port " << Hex(actual) << '\n';
            }
        } else if (kind == "veh") {
            std::array<std::uint8_t, 4> wheels{};
            for (auto& w : wheels) {
                int value = 0;
                in >> value;
                w = static_cast<std::uint8_t>(value);
            }
            const float b = F(in), expected = F(in);
            const float actual = sa::VehicleContactSurfaceBrightness(wheels, b);
            ++vehRecords;
            if (std::bit_cast<std::uint32_t>(actual) != std::bit_cast<std::uint32_t>(expected) && ++vehFailures <= 5) {
                std::cerr << line << ": port " << Hex(actual) << '\n';
            }
        } else if (kind == "scene") {
            int index = 0, count = 0;
            in >> index >> count >> pedType;
            balance = F(in);
            startBrightness = F(in);
            world = std::make_unique<sa::CollisionWorld>();
            physics = std::make_unique<sa::PedPhysicsWorld>(*world, surfaces);
            physics->dnBalance = balance;
            sceneFailed = false;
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
            ped.status = pedType == 0 || pedType == 1 ? 0 : 4;
            Parse(in, ped);
            ped.currentRotation = 0.0f;
            ped.contactSurfaceBrightness = startBrightness;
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
            std::string equals;
            in >> equals;
            const float expected = F(in);
            const sa::Vector3 position = V(in);
            int standing = 0;
            in >> standing;
            physics->ProcessFrame(ped, input);
            ++frames;
            changed += ped.contactSurfaceBrightness != startBrightness;
            const auto same = [](float a, float b) { return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b); };
            if (!same(ped.contactSurfaceBrightness, expected) || !same(ped.matrix.position.x, position.x) ||
                !same(ped.matrix.position.y, position.y) || !same(ped.matrix.position.z, position.z) ||
                static_cast<int>(ped.IsStanding()) != standing) {
                sceneFailed = true;
                if (++failedScenes <= 10) {
                    std::cerr << "scene " << scenes - 1 << " frame " << frames << ": brightness port "
                              << Hex(ped.contactSurfaceBrightness) << " exe " << Hex(expected) << ", z port "
                              << Hex(ped.matrix.position.z) << " exe " << Hex(position.z) << '\n';
                }
            }
        }
    }
    std::cout << colRecords << " GetCurrentLighting (" << colFailures << " differ), " << vehRecords
              << " CalculateLightingFromCollision (" << vehFailures << " differ), " << scenes << " scenes, " << frames
              << " ped frames (" << changed << " with a changed brightness), " << failedScenes << " scenes differ\n";
    return colFailures == 0 && vehFailures == 0 && failedScenes == 0 && colRecords > 0 && vehRecords > 0 && scenes > 0 &&
                   changed > 0
               ? 0
               : 1;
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
    std::cout << "contact lighting behaviour ok\n";
    return 0;
}
